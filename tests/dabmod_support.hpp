// =============================================================================
// SYNWAVE - tests/dabmod_support.hpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
// What the tests of the DAB modulator share: a writer of SIMULATED ETI(NI) frames with a fixed seed, and a plain receiver
// for samples without noise, for the four transmission modes (hard decisions, its own Viterbi decoder).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <random>
#include <vector>

#include "synwave/dabmod/modulator.hpp"

#define CHECK(condition)                                            \
    do {                                                            \
        if (!(condition)) {                                         \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #condition); \
            return 1;                                               \
        }                                                           \
    } while (false)

namespace dabtest {

using namespace synwave::rf::dabmod;

struct Channel {
    unsigned scid, sad, tpl, kbps;
};

inline Bytes random_bytes(std::mt19937& source, std::size_t count) {
    Bytes out(count);
    for (auto& b : out) b = static_cast<std::uint8_t>(source() >> 7);
    return out;
}

inline void put16(Bytes& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value >> 8));
    out.push_back(static_cast<std::uint8_t>(value));
}

// One frame of 6 144 bytes with logical frame number `count`.
inline Bytes write_eti(unsigned mode_number, unsigned count, const Bytes& fic, const std::vector<Channel>& channels,
                       const std::vector<Bytes>& data, std::uint32_t tsta = 0xFFFFFF) {
    std::size_t words = channels.size() + 1 + fic.size() / 4;
    for (const Bytes& d : data) words += d.size() / 4;
    Bytes header{static_cast<std::uint8_t>(count % 250), static_cast<std::uint8_t>(0x80U | channels.size()),
                 static_cast<std::uint8_t>(((count % 8) << 5) | ((mode_number % 4) << 3) | (words >> 8)),
                 static_cast<std::uint8_t>(words)};
    for (std::size_t s = 0; s < channels.size(); ++s) {
        const Channel& c = channels[s];
        const std::size_t length = data[s].size() / 8;
        header.push_back(static_cast<std::uint8_t>((c.scid << 2) | (c.sad >> 8)));
        header.push_back(static_cast<std::uint8_t>(c.sad));
        header.push_back(static_cast<std::uint8_t>((c.tpl << 2) | (length >> 8)));
        header.push_back(static_cast<std::uint8_t>(length));
    }
    put16(header, 0xFFFF);  // MNSC
    Bytes out{0xFF};
    const std::uint32_t sync = count % 2 == 0 ? 0x073AB6U : 0xF8C549U;
    out.push_back(static_cast<std::uint8_t>(sync >> 16));
    put16(out, static_cast<std::uint16_t>(sync));
    out.insert(out.end(), header.begin(), header.end());
    put16(out, crc16(header.data(), header.size()));
    Bytes stream = fic;
    for (const Bytes& d : data) stream.insert(stream.end(), d.begin(), d.end());
    out.insert(out.end(), stream.begin(), stream.end());
    put16(out, crc16(stream.data(), stream.size()));
    put16(out, 0xFFFF);
    out.push_back(0xFF);             // reserved byte, then the time stamp: 0xFFFFFF is none
    out.push_back(static_cast<std::uint8_t>(tsta >> 16));
    put16(out, static_cast<std::uint16_t>(tsta));
    out.resize(kEtiFrameBytes, 0x55);
    return out;
}

// The sub-channels of the tests: equal protection of both sets and unequal protection.
inline std::vector<Channel> mixed_channels() {
    return {{1, 0, 0x22, 64}, {7, 48, 0x25, 64}, {9, 90, 0x10 + 2, 128}, {12, 186, 0x20, 8}, {33, 198, 0x10 + 4, 32},
            {63, 300, 0x23, 96}};
}

struct Multiplex {
    std::vector<EtiFrame> frames;
    std::vector<Bytes> raw;
};

inline Multiplex make_multiplex(unsigned mode_number, unsigned count, const std::vector<Channel>& channels, unsigned seed,
                                unsigned first = 0) {
    std::mt19937 source(seed);
    Multiplex out;
    for (unsigned n = first; n < first + count; ++n) {
        std::vector<Bytes> data;
        for (const Channel& c : channels) data.push_back(random_bytes(source, c.kbps * 3U));
        out.raw.push_back(write_eti(mode_number, n, random_bytes(source, mode(mode_number).fic_bytes), channels, data));
        EtiFrame frame;
        std::string error;
        if (!read_eti_frame(out.raw.back().data(), frame, error)) std::printf("test ETI refused: %s\n", error.c_str());
        out.frames.push_back(std::move(frame));
    }
    return out;
}

// The hard decisions of the 2K bits of the symbols 2 to L of one transmission frame at `os` times 2.048 MS/s.
inline Bits demodulate(const Mode& m, const Sample* frame, unsigned os) {
    const std::size_t size = m.fft * os;
    const InverseFft fft(size);
    const std::vector<int> carriers = frequency_interleaver(m);
    std::vector<std::complex<double>> previous, current(size);
    Bits out(m.frame_bits(), 0);
    for (std::size_t l = 0; l < m.symbols; ++l) {
        // The window starts half way into the guard interval, so a filter may spread the symbol either way.
        const Sample* at = frame + m.null_length * os + l * m.symbol_length() * os + m.guard * os / 2;
        for (std::size_t t = 0; t < size; ++t) current[t] = std::conj(std::complex<double>(at[t].real(), at[t].imag()));
        fft.run(current);
        for (auto& v : current) v = std::conj(v);
        if (l > 0) {
            std::uint8_t* p = out.data() + (l - 1) * m.symbol_bits();
            for (std::size_t n = 0; n < m.carriers; ++n) {
                const int k = carriers[n];
                const std::size_t bin = k >= 0 ? static_cast<std::size_t>(k) : size - static_cast<std::size_t>(-k);
                const std::complex<double> y = current[bin] * std::conj(previous[bin]);
                p[n] = y.real() < 0 ? 1 : 0;
                p[n + m.carriers] = y.imag() < 0 ? 1 : 0;
            }
        }
        previous = current;
    }
    return out;
}

// Puncturing undone and Viterbi decoding of one codeword, then the energy dispersal undone: the bytes of a logical frame.
inline Bytes decode(const std::uint8_t* word, const Profile& profile) {
    const std::size_t data = profile.input_bits();
    std::vector<std::array<int, 4>> soft(data + 6, {0, 0, 0, 0});  // +1 and -1 for a bit sent, 0 for a punctured one
    std::size_t at = 0, run = 0, left = std::size_t{profile.blocks[0]} * 32;
    for (std::size_t i = 0; i < data + 6; ++i) {
        unsigned kept = 0xC;
        if (i < data) {
            while (left == 0) left = std::size_t{profile.blocks[++run]} * 32;
            --left;
            kept = (kPuncturing[profile.indices[run] - 1] >> (28 - 4 * (i % 8))) & 0xFU;
        }
        for (unsigned j = 0; j < 4; ++j) {
            if ((kept >> (3 - j)) & 1U) soft[i][j] = word[at++] != 0 ? -1 : 1;
        }
    }
    // State: the last six input bits, the newest in the most significant place. The polynomials of clause 11.1.1.
    constexpr std::array<std::array<unsigned, 5>, 3> taps{{{2, 3, 5, 6, 0}, {1, 2, 3, 6, 0}, {1, 4, 6, 0, 0}}};
    std::vector<std::array<std::uint8_t, 64>> from(data + 6);
    std::array<int, 64> score;
    score.fill(-1000000);
    score[0] = 0;
    for (std::size_t i = 0; i < data + 6; ++i) {
        std::array<int, 64> next;
        next.fill(-2000000);
        for (unsigned state = 0; state < 64; ++state) {
            for (unsigned bit = 0; bit < 2; ++bit) {
                const auto past = [state](unsigned delay) { return (state >> (6 - delay)) & 1U; };
                int gain = 0;
                for (unsigned j = 0; j < 4; ++j) {
                    unsigned parity = bit;
                    for (const unsigned d : taps[j % 3]) {
                        if (d != 0) parity ^= past(d);
                    }
                    gain += soft[i][j] * (parity != 0 ? -1 : 1);
                }
                const unsigned to = (state >> 1) | (bit << 5);
                if (score[state] + gain > next[to]) {
                    next[to] = score[state] + gain;
                    from[i][to] = static_cast<std::uint8_t>(state);
                }
            }
        }
        score = next;
    }
    Bits bits(data + 6);
    unsigned state = 0;
    for (std::size_t i = data + 6; i-- > 0;) {
        bits[i] = static_cast<std::uint8_t>(state >> 5);
        state = from[i][state];
    }
    Bytes out(data / 8, 0);
    unsigned prbs = 0x1FF;
    for (std::size_t i = 0; i < data; ++i) {
        const unsigned bit = ((prbs >> 8) ^ (prbs >> 4)) & 1U;
        prbs = ((prbs << 1) | bit) & 0x1FFU;
        out[i / 8] = static_cast<std::uint8_t>(out[i / 8] | ((bits[i] ^ bit) << (7 - i % 8)));
    }
    return out;
}

}  // namespace dabtest

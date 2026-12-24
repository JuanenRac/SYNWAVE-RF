// =============================================================================
// SYNWAVE - include/synwave/dabmod/coding.hpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
// Energy dispersal (clause 10), punctured convolutional code (clause 11) and time interleaving (clause 12) of ETSI EN 300 401.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "synwave/dabmod/tables.hpp"

namespace synwave::rf::dabmod {

using Bits = std::vector<std::uint8_t>;  // one bit in each byte
using Bytes = std::vector<std::uint8_t>;

// x^9 + x^5 + 1 with every stage at one before the first bit (clause 10).
class Prbs {
public:
    unsigned next() {
        const unsigned bit = ((stages_ >> 8) ^ (stages_ >> 4)) & 1U;
        stages_ = ((stages_ << 1) | bit) & 0x1FFU;
        return bit;
    }

private:
    unsigned stages_ = 0x1FF;
};

// A protection profile: up to four runs of 128-bit blocks of the mother codeword, each with its puncturing index.
struct Profile {
    std::array<unsigned, 4> blocks{};
    std::array<unsigned, 4> indices{};
    unsigned padding_bits = 0;

    std::size_t input_bits() const {
        std::size_t total = 0;
        for (const unsigned l : blocks) total += l;
        return total * 32;
    }
    std::size_t output_bits() const {
        std::size_t total = 12 + padding_bits;  // the punctured tail of clause 11.1.2
        for (std::size_t r = 0; r < blocks.size(); ++r) total += std::size_t{blocks[r]} * 4 * (8 + indices[r]);
        return total;
    }
};

// Clause 11.2: the FIC, 768 bits of input (1 024 in mode III).
inline Profile fic_profile(const Mode& m) { return Profile{{m.number == 3 ? 29U : 21U, 3U, 0U, 0U}, {16U, 15U, 0U, 0U}, 0U}; }

// Clause 11.3.2: equal error protection. `set_b` selects the rates in multiples of 32 kbit/s; `level` is 1 to 4.
inline std::optional<Profile> eep_profile(unsigned bitrate_kbps, bool set_b, unsigned level) {
    if (level < 1 || level > 4 || bitrate_kbps == 0 || bitrate_kbps % (set_b ? 32U : 8U) != 0 || bitrate_kbps > 1824) return std::nullopt;
    const unsigned n = bitrate_kbps / (set_b ? 32U : 8U);
    Profile p;
    if (set_b) {
        const std::array<unsigned, 4> first{10, 6, 4, 2};
        p = Profile{{24 * n - 3, 3, 0, 0}, {first[level - 1], first[level - 1] - 1, 0, 0}, 0};
    } else if (level == 1) {
        p = Profile{{6 * n - 3, 3, 0, 0}, {24, 23, 0, 0}, 0};
    } else if (level == 2) {
        p = n == 1 ? Profile{{5, 1, 0, 0}, {13, 12, 0, 0}, 0} : Profile{{2 * n - 3, 4 * n + 3, 0, 0}, {14, 13, 0, 0}, 0};
    } else if (level == 3) {
        p = Profile{{6 * n - 3, 3, 0, 0}, {8, 7, 0, 0}, 0};
    } else {
        p = Profile{{4 * n - 3, 2 * n + 3, 0, 0}, {3, 2, 0, 0}, 0};
    }
    if (p.output_bits() > kCifBits) return std::nullopt;
    return p;
}

// Clause 11.3.1: unequal error protection; `level` is 1 to 5.
inline std::optional<Profile> uep_profile(unsigned bitrate_kbps, unsigned level) {
    for (const UepProfile& u : kUep) {
        if (u.bitrate_kbps == bitrate_kbps && u.level == level) return Profile{u.blocks, u.indices, u.padding_bits};
    }
    return std::nullopt;
}

// Energy dispersal, then the mother code of rate 1/4 (octal 133, 171, 145, 133, constraint length 7), then puncturing and
// padding. `bytes` holds profile.input_bits() / 8 bytes, the first bit in the most significant place.
inline Bits encode(const std::uint8_t* bytes, const Profile& profile) {
    constexpr std::array<unsigned, 4> generators{0133, 0171, 0145, 0133};
    Bits out;
    out.reserve(profile.output_bits());
    Prbs dispersal;
    unsigned window = 0;  // the newest bit in the seventh place
    const std::size_t data = profile.input_bits();
    std::size_t run = 0, left = std::size_t{profile.blocks[0]} * 32;  // input bits of the current run
    std::uint32_t vector = 0;
    for (std::size_t i = 0; i < data + 6; ++i) {
        const unsigned bit = i < data ? (((bytes[i / 8] >> (7 - i % 8)) & 1U) ^ dispersal.next()) : 0U;
        window = (window >> 1) | (bit << 6);
        unsigned kept = 0xC;  // the four mother bits of a tail bit: 1100
        if (i < data) {
            while (left == 0) left = std::size_t{profile.blocks[++run]} * 32;
            --left;
            vector = kPuncturing[profile.indices[run] - 1];
            kept = (vector >> (28 - 4 * (i % 8))) & 0xFU;  // a sub-block of 32 mother bits holds eight input bits
        }
        for (unsigned j = 0; j < 4; ++j) {
            if (((kept >> (3 - j)) & 1U) == 0) continue;
            unsigned v = window & generators[j];
            v ^= v >> 4;
            v ^= v >> 2;
            v ^= v >> 1;
            out.push_back(static_cast<std::uint8_t>(v & 1U));
        }
    }
    out.insert(out.end(), profile.padding_bits, 0);
    return out;
}

// Clause 12: a bit at place i of the codeword of CIF r - d(i mod 16) is sent in CIF r. It starts empty (zeros), so the
// first fifteen logical frames of a signal are not complete.
class TimeInterleaver {
public:
    Bits next(Bits codeword) {
        static constexpr std::array<std::size_t, 16> delay{0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15};
        const std::size_t length = codeword.size();
        history_[slot_] = std::move(codeword);
        Bits out(length, 0);
        for (std::size_t i = 0; i < length; ++i) {
            const Bits& source = history_[(slot_ + 16 - delay[i % 16]) % 16];
            if (i < source.size()) out[i] = source[i];
        }
        slot_ = (slot_ + 1) % 16;
        return out;
    }

private:
    std::array<Bits, 16> history_{};
    std::size_t slot_ = 0;
};

}  // namespace synwave::rf::dabmod

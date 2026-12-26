// =============================================================================
// SYNWAVE - include/synwave/dabmod/coding.hpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
// Energy dispersal (clause 10), punctured convolutional code (clause 11) and time interleaving (clause 12) of ETSI EN 300 401.
#pragma once

#include <algorithm>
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

// Coded bits packed 64 to a word, the first one in the most significant place.
using Words = std::vector<std::uint64_t>;

namespace coding_detail {

constexpr std::size_t kMaxInputBytes = 1824 * 3;  // the largest logical frame of a sub-channel

struct Tables {
    // The 32 mother bits of eight input bits are state[six bits before them] xor byte[the eight]: the code is linear.
    std::array<std::uint32_t, 64> state{};
    std::array<std::uint32_t, 256> byte{};
    std::array<std::array<std::uint8_t, 256>, 256> compress{};  // the bits of [value] under [mask], side by side
    std::array<std::uint8_t, 256> ones{};
    std::array<std::uint8_t, kMaxInputBytes> dispersal{};  // the sequence of clause 10, eight bits to a byte

    Tables() {
        // The mother code of rate 1/4 (octal 133, 171, 145, 133, constraint length 7), bit by bit; `window` holds the
        // newest input bit in its seventh place.
        const auto mother = [](unsigned before, unsigned value) {
            constexpr std::array<unsigned, 4> generators{0133, 0171, 0145, 0133};
            unsigned window = 0;
            for (int i = 5; i >= 0; --i) window = (window >> 1) | (((before >> i) & 1U) << 6);
            std::uint32_t out = 0;
            for (int i = 7; i >= 0; --i) {
                window = (window >> 1) | (((value >> i) & 1U) << 6);
                for (const unsigned generator : generators) {
                    unsigned v = window & generator;
                    v ^= v >> 4;
                    v ^= v >> 2;
                    v ^= v >> 1;
                    out = (out << 1) | (v & 1U);
                }
            }
            return out;
        };
        for (unsigned s = 0; s < 64; ++s) state[s] = mother(s, 0);
        for (unsigned v = 0; v < 256; ++v) byte[v] = mother(0, v);
        for (unsigned mask = 0; mask < 256; ++mask) {
            for (unsigned b = 0; b < 8; ++b) ones[mask] = static_cast<std::uint8_t>(ones[mask] + ((mask >> b) & 1U));
            for (unsigned value = 0; value < 256; ++value) {
                unsigned kept = 0;
                for (int b = 7; b >= 0; --b) {
                    if ((mask >> b) & 1U) kept = (kept << 1) | ((value >> b) & 1U);
                }
                compress[mask][value] = static_cast<std::uint8_t>(kept);
            }
        }
        Prbs prbs;
        for (auto& out : dispersal) {
            unsigned v = 0;
            for (int b = 0; b < 8; ++b) v = (v << 1) | prbs.next();
            out = static_cast<std::uint8_t>(v);
        }
    }
};

inline const Tables& tables() {
    static const Tables t;
    return t;
}

// Appends bits to words that start at zero.
class BitWriter {
public:
    explicit BitWriter(std::uint64_t* out) : out_(out) {}
    void put(std::uint32_t value, unsigned count) {  // the lowest `count` bits of `value`, at most 32
        if (count == 0) return;
        const unsigned room = 64 - used_;
        if (count < room) {
            word_ |= std::uint64_t{value} << (room - count);
            used_ += count;
        } else {
            used_ = count - room;
            *out_++ = word_ | (std::uint64_t{value} >> used_);
            word_ = used_ == 0 ? 0 : std::uint64_t{value} << (64 - used_);
        }
    }
    void finish() {
        if (used_ != 0) *out_ = word_;
    }

private:
    std::uint64_t* out_;
    std::uint64_t word_ = 0;
    unsigned used_ = 0;
};

}  // namespace coding_detail

// Energy dispersal, then the mother code, then puncturing and padding. `bytes` holds profile.input_bits() / 8 bytes, the
// first bit in the most significant place; `out` takes (profile.output_bits() + 63) / 64 words.
inline void encode_words(const std::uint8_t* bytes, const Profile& profile, std::uint64_t* out) {
    const coding_detail::Tables& t = coding_detail::tables();
    std::fill(out, out + (profile.output_bits() + 63) / 64, std::uint64_t{0});
    coding_detail::BitWriter writer(out);
    const auto put = [&t, &writer](std::uint32_t mother, std::uint32_t vector) {
        std::uint32_t kept = 0;
        unsigned count = 0;
        for (int shift = 24; shift >= 0; shift -= 8) {
            const unsigned mask = (vector >> shift) & 0xFFU;
            kept = (kept << t.ones[mask]) | t.compress[mask][(mother >> shift) & 0xFFU];
            count += t.ones[mask];
        }
        writer.put(kept, count);
    };
    unsigned state = 0;
    std::size_t at = 0;
    for (std::size_t run = 0; run < profile.blocks.size(); ++run) {
        if (profile.blocks[run] == 0) continue;
        const std::uint32_t vector = kPuncturing[profile.indices[run] - 1];
        for (std::size_t end = at + std::size_t{profile.blocks[run]} * 4; at < end; ++at) {  // a block holds four bytes
            const unsigned value = bytes[at] ^ t.dispersal[at];
            put(t.state[state] ^ t.byte[value], vector);
            state = value & 0x3FU;
        }
    }
    put(t.state[state], 0xCCCCCC00U);  // the six zero bits of the tail, two of four mother bits kept (clause 11.1.2)
    writer.finish();
}

inline Bits unpack(const std::uint64_t* words, std::size_t bits) {
    Bits out(bits);
    for (std::size_t i = 0; i < bits; ++i) out[i] = static_cast<std::uint8_t>((words[i / 64] >> (63 - i % 64)) & 1U);
    return out;
}

// Clause 12: a bit at place i of the codeword of CIF r - d(i mod 16) is sent in CIF r. It starts empty (zeros), so the
// first fifteen logical frames of a signal are not complete. Codewords are whole words. Their length may change (a multiplex
// reconfiguration, clause 6.5): each bit keeps its delay, and `width` says how many words the sub-channel occupies now
// (0: as many as the codeword has). What a shorter or missing codeword does not have is sent as zeros.
class TimeInterleaver {
public:
    void next(const std::uint64_t* codeword, std::size_t words, std::uint64_t* out, std::size_t width = 0) {
        static constexpr std::array<std::size_t, 16> delay{0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15};
        if (width == 0) width = words;
        history_[slot_].assign(codeword, codeword + words);
        std::fill(out, out + width, std::uint64_t{0});
        for (std::size_t place = 0; place < 16; ++place) {
            const std::uint64_t mask = std::uint64_t{0x8000800080008000U} >> place;  // the bits i with i mod 16 = place
            const Words& source = history_[(slot_ + 16 - delay[place]) % 16];
            for (std::size_t w = 0, end = std::min(width, source.size()); w < end; ++w) out[w] |= source[w] & mask;
        }
        slot_ = (slot_ + 1) % 16;
    }

private:
    std::array<Words, 16> history_;
    std::size_t slot_ = 0;
};

}  // namespace synwave::rf::dabmod

// =============================================================================
// SYNWAVE - include/synwave/dabmod/tables.hpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
// Figures of ETSI EN 300 401: transmission modes, puncturing, protection profiles, phase reference and frequency
// interleaving. Modes II, III and IV are those of V1.4.1; later editions of the standard keep mode I only.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace synwave::rf::dabmod {

constexpr std::size_t kElementaryRateHz = 2048000;
constexpr std::size_t kCuBits = 64;
constexpr std::size_t kCapacityUnits = 864;
constexpr std::size_t kCifBits = kCapacityUnits * kCuBits;  // 55 296

// Table 38 and clauses 5.1 and 14.4. Lengths are in samples at 2.048 MS/s.
struct Mode {
    unsigned number;               // 1 to 4
    std::size_t carriers;          // K
    std::size_t symbols;           // L: OFDM symbols of a transmission frame after the null symbol
    std::size_t fft;               // Tu
    std::size_t guard;             // delta
    std::size_t null_length;       // TNULL
    std::size_t cifs;              // CIFs, and ETI frames, of a transmission frame
    std::size_t fic_symbols;       // symbols of the Fast Information Channel
    std::size_t fic_bytes;         // FIC bytes of one ETI frame
    std::size_t fic_coded_bits;    // and their coded length

    constexpr std::size_t symbol_length() const { return fft + guard; }
    constexpr std::size_t frame_samples() const { return null_length + symbols * symbol_length(); }
    constexpr std::size_t symbol_bits() const { return 2 * carriers; }
    constexpr std::size_t frame_bits() const { return (symbols - 1) * symbol_bits(); }
};

inline constexpr std::array<Mode, 4> kModes{{{1, 1536, 76, 2048, 504, 2656, 4, 3, 96, 2304},
                                             {2, 384, 76, 512, 126, 664, 1, 3, 96, 2304},
                                             {3, 192, 153, 256, 63, 345, 1, 8, 128, 3072},
                                             {4, 768, 76, 1024, 252, 1328, 2, 3, 96, 2304}}};

// `number` from 1 to 4; anything else is refused by the callers before.
constexpr const Mode& mode(unsigned number) { return kModes[(number - 1) & 3U]; }

// Table 29: the puncturing vectors PI = 1 to 24, first bit of the 32 mother bits in the most significant place.
inline constexpr std::array<std::uint32_t, 24> kPuncturing{
    0xC8888888, 0xC888C888, 0xC8C8C888, 0xC8C8C8C8, 0xCCC8C8C8, 0xCCC8CCC8,
    0xCCCCCCC8, 0xCCCCCCCC, 0xECCCCCCC, 0xECCCECCC, 0xECECECCC, 0xECECECEC,
    0xEEECECEC, 0xEEECEEEC, 0xEEEEEEEC, 0xEEEEEEEE, 0xFEEEEEEE, 0xFEEEFEEE,
    0xFEFEFEEE, 0xFEFEFEFE, 0xFFFEFEFE, 0xFFFEFFFE, 0xFFFFFFFE, 0xFFFFFFFF,
};

// Table 31: unequal error protection of audio sub-channels.
struct UepProfile {
    unsigned bitrate_kbps;
    unsigned level;  // 1 to 5
    unsigned size_cu;
    std::array<unsigned, 4> blocks;    // L1 to L4
    std::array<unsigned, 4> indices;   // PI1 to PI4
    unsigned padding_bits;
};

inline constexpr std::array<UepProfile, 64> kUep{{
{32, 5, 16, {3, 4, 17, 0}, {5, 3, 2, 0}, 0},
    {32, 4, 21, {3, 3, 18, 0}, {11, 6, 5, 0}, 0},
    {32, 3, 24, {3, 4, 14, 3}, {15, 9, 6, 8}, 0},
    {32, 2, 29, {3, 4, 14, 3}, {22, 13, 8, 13}, 0},
    {32, 1, 35, {3, 5, 13, 3}, {24, 17, 12, 17}, 4},
    {48, 5, 24, {4, 3, 26, 3}, {5, 4, 2, 3}, 0},
    {48, 4, 29, {3, 4, 26, 3}, {9, 6, 4, 6}, 0},
    {48, 3, 35, {3, 4, 26, 3}, {15, 10, 6, 9}, 4},
    {48, 2, 42, {3, 4, 26, 3}, {24, 14, 8, 15}, 0},
    {48, 1, 52, {3, 5, 25, 3}, {24, 18, 13, 18}, 0},
    {56, 5, 29, {6, 10, 23, 3}, {5, 4, 2, 3}, 0},
    {56, 4, 35, {6, 10, 23, 3}, {9, 6, 4, 5}, 0},
    {56, 3, 42, {6, 12, 21, 3}, {16, 7, 6, 9}, 0},
    {56, 2, 52, {6, 10, 23, 3}, {23, 13, 8, 13}, 8},
    {64, 5, 32, {6, 9, 31, 2}, {5, 3, 2, 3}, 0},
    {64, 4, 42, {6, 9, 33, 0}, {11, 6, 5, 0}, 0},
    {64, 3, 48, {6, 12, 27, 3}, {16, 8, 6, 9}, 0},
    {64, 2, 58, {6, 10, 29, 3}, {23, 13, 8, 13}, 8},
    {64, 1, 70, {6, 11, 28, 3}, {24, 18, 12, 18}, 4},
    {80, 5, 40, {6, 10, 41, 3}, {6, 3, 2, 3}, 0},
    {80, 4, 52, {6, 10, 41, 3}, {11, 6, 5, 6}, 0},
    {80, 3, 58, {6, 11, 40, 3}, {16, 8, 6, 7}, 0},
    {80, 2, 70, {6, 10, 41, 3}, {23, 13, 8, 13}, 8},
    {80, 1, 84, {6, 10, 41, 3}, {24, 17, 12, 18}, 4},
    {96, 5, 48, {7, 9, 53, 3}, {5, 4, 2, 4}, 0},
    {96, 4, 58, {7, 10, 52, 3}, {9, 6, 4, 6}, 0},
    {96, 3, 70, {6, 12, 51, 3}, {16, 9, 6, 10}, 4},
    {96, 2, 84, {6, 10, 53, 3}, {22, 12, 9, 12}, 0},
    {96, 1, 104, {6, 13, 50, 3}, {24, 18, 13, 19}, 0},
    {112, 5, 58, {14, 17, 50, 3}, {5, 4, 2, 5}, 0},
    {112, 4, 70, {11, 21, 49, 3}, {9, 6, 4, 8}, 0},
    {112, 3, 84, {11, 23, 47, 3}, {16, 8, 6, 9}, 0},
    {112, 2, 104, {11, 21, 49, 3}, {23, 12, 9, 14}, 4},
    {128, 5, 64, {12, 19, 62, 3}, {5, 3, 2, 4}, 0},
    {128, 4, 84, {11, 21, 61, 3}, {11, 6, 5, 7}, 0},
    {128, 3, 96, {11, 22, 60, 3}, {16, 9, 6, 10}, 4},
    {128, 2, 116, {11, 21, 61, 3}, {22, 12, 9, 14}, 0},
    {128, 1, 140, {11, 20, 62, 3}, {24, 17, 13, 19}, 8},
    {160, 5, 80, {11, 19, 87, 3}, {5, 4, 2, 4}, 0},
    {160, 4, 104, {11, 23, 83, 3}, {11, 6, 5, 9}, 0},
    {160, 3, 116, {11, 24, 82, 3}, {16, 8, 6, 11}, 0},
    {160, 2, 140, {11, 21, 85, 3}, {22, 11, 9, 13}, 0},
    {160, 1, 168, {11, 22, 84, 3}, {24, 18, 12, 19}, 0},
    {192, 5, 96, {11, 20, 110, 3}, {6, 4, 2, 5}, 0},
    {192, 4, 116, {11, 22, 108, 3}, {10, 6, 4, 9}, 0},
    {192, 3, 140, {11, 24, 106, 3}, {16, 10, 6, 11}, 0},
    {192, 2, 168, {11, 20, 110, 3}, {22, 13, 9, 13}, 8},
    {192, 1, 208, {11, 21, 109, 3}, {24, 20, 13, 24}, 0},
    {224, 5, 116, {12, 22, 131, 3}, {8, 6, 2, 6}, 4},
    {224, 4, 140, {12, 26, 127, 3}, {12, 8, 4, 11}, 0},
    {224, 3, 168, {11, 20, 134, 3}, {16, 10, 7, 9}, 0},
    {224, 2, 208, {11, 22, 132, 3}, {24, 16, 10, 15}, 0},
    {224, 1, 232, {11, 24, 130, 3}, {24, 20, 12, 20}, 4},
    {256, 5, 128, {11, 24, 154, 3}, {6, 5, 2, 5}, 0},
    {256, 4, 168, {11, 24, 154, 3}, {12, 9, 5, 10}, 4},
    {256, 3, 192, {11, 27, 151, 3}, {16, 10, 7, 10}, 0},
    {256, 2, 232, {11, 22, 156, 3}, {24, 14, 10, 13}, 8},
    {256, 1, 280, {11, 26, 152, 3}, {24, 19, 14, 18}, 4},
    {320, 5, 160, {11, 26, 200, 3}, {8, 5, 2, 6}, 4},
    {320, 4, 208, {11, 25, 201, 3}, {13, 9, 5, 10}, 8},
    {320, 2, 280, {11, 26, 200, 3}, {24, 17, 9, 17}, 0},
    {384, 5, 192, {11, 27, 247, 3}, {8, 6, 2, 7}, 0},
    {384, 3, 280, {11, 24, 250, 3}, {16, 9, 7, 10}, 4},
    {384, 1, 416, {12, 28, 245, 3}, {24, 20, 14, 23}, 8},
}};

// Table 43: the values h(i, j) of the phase reference symbol.
inline constexpr std::array<std::array<std::uint8_t, 32>, 4> kPhaseH{{
    {0, 2, 0, 0, 0, 0, 1, 1, 2, 0, 0, 0, 2, 2, 1, 1, 0, 2, 0, 0, 0, 0, 1, 1, 2, 0, 0, 0, 2, 2, 1, 1},
    {0, 3, 2, 3, 0, 1, 3, 0, 2, 1, 2, 3, 2, 3, 3, 0, 0, 3, 2, 3, 0, 1, 3, 0, 2, 1, 2, 3, 2, 3, 3, 0},
    {0, 0, 0, 2, 0, 2, 1, 3, 2, 2, 0, 2, 2, 0, 1, 3, 0, 0, 0, 2, 0, 2, 1, 3, 2, 2, 0, 2, 2, 0, 1, 3},
    {0, 1, 2, 1, 0, 3, 3, 2, 2, 3, 2, 1, 2, 1, 3, 2, 0, 1, 2, 1, 0, 3, 3, 2, 2, 3, 2, 1, 2, 1, 3, 2}}};

struct PhaseBlock {
    std::uint8_t row;    // i
    std::uint8_t shift;  // n
};

// Tables 39 to 42: (i, n) of each block of 32 carriers, from k = -K/2 to k = K/2, the block of k = 0 not existing.
inline constexpr std::array<PhaseBlock, 48> kPhaseMode1{{
    {0, 1}, {1, 2}, {2, 0}, {3, 1}, {0, 3}, {1, 2}, {2, 2}, {3, 3}, {0, 2}, {1, 1}, {2, 2}, {3, 3},
    {0, 1}, {1, 2}, {2, 3}, {3, 3}, {0, 2}, {1, 2}, {2, 2}, {3, 1}, {0, 1}, {1, 3}, {2, 1}, {3, 2},
    {0, 3}, {3, 1}, {2, 1}, {1, 1}, {0, 2}, {3, 2}, {2, 1}, {1, 0}, {0, 2}, {3, 2}, {2, 3}, {1, 3},
    {0, 0}, {3, 2}, {2, 1}, {1, 3}, {0, 3}, {3, 3}, {2, 3}, {1, 0}, {0, 3}, {3, 0}, {2, 1}, {1, 1}}};
inline constexpr std::array<PhaseBlock, 12> kPhaseMode2{{
    {0, 2}, {1, 3}, {2, 2}, {3, 2}, {0, 1}, {1, 2}, {2, 0}, {1, 2}, {0, 2}, {3, 1}, {2, 0}, {1, 3}}};
inline constexpr std::array<PhaseBlock, 6> kPhaseMode3{{{0, 2}, {1, 3}, {2, 0}, {3, 2}, {2, 2}, {1, 2}}};
inline constexpr std::array<PhaseBlock, 24> kPhaseMode4{{
    {0, 0}, {1, 1}, {2, 1}, {3, 2}, {0, 2}, {1, 2}, {2, 0}, {3, 3}, {0, 3}, {1, 1}, {2, 3}, {3, 2},
    {0, 0}, {3, 1}, {2, 0}, {1, 2}, {0, 0}, {3, 1}, {2, 2}, {1, 2}, {0, 2}, {3, 1}, {2, 3}, {1, 0}}};

// Clause 14.3.2: the phase of carrier k of the phase reference symbol in quarters of a turn; 0 for k = 0 or outside.
inline unsigned phase_reference_quarters(const Mode& m, int k) {
    const int half = static_cast<int>(m.carriers / 2);
    if (k == 0 || k < -half || k > half) return 0;
    const std::size_t position = static_cast<std::size_t>(k < 0 ? k + half : k + half - 1);
    const std::size_t block = position / 32;
    const PhaseBlock entry = m.number == 1 ? kPhaseMode1[block] : m.number == 2 ? kPhaseMode2[block]
                             : m.number == 3 ? kPhaseMode3[block] : kPhaseMode4[block];
    return (kPhaseH[entry.row][position % 32] + entry.shift) % 4U;
}

// Clause 14.6: the carrier k (-K/2 to K/2, never 0) of each of the K QPSK symbols of an OFDM symbol.
inline std::vector<int> frequency_interleaver(const Mode& m) {
    const std::size_t n = m.fft;
    std::vector<int> out;
    out.reserve(m.carriers);
    std::size_t value = 0;
    for (std::size_t i = 0; i < n; ++i) {
        if (value >= n / 8 && value <= n - n / 8 && value != n / 2) out.push_back(static_cast<int>(value) - static_cast<int>(n / 2));
        value = (13 * value + n / 4 - 1) % n;
    }
    return out;
}

}  // namespace synwave::rf::dabmod

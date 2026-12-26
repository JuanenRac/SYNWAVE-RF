// =============================================================================
// SYNWAVE - include/synwave/dabmod/tii.hpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
// Transmitter identification (TII) of transmission mode I, EN 300 401 clause 14.8: what one transmitter of a single
// frequency network puts in the null symbol. The main identifier is the pattern (0 to 69: which four of eight carrier groups),
// the sub identifier the comb (0 to 23). Both carriers of a pair take the phase of the phase reference symbol of the first.
#pragma once

#include <array>
#include <stdexcept>
#include <vector>

namespace synwave::rf::dabmod {

constexpr unsigned kTiiMains = 70, kTiiSubs = 24;

// One transmitter of a single frequency network in the null symbol, as a receiver would see it.
struct TiiTransmitter {
    unsigned main = 0, sub = 0;
    double level_db = 0.0;  // against the data carriers
    double delay_us = 0.0;
};

// The word of eight bits with four ones of a main identifier, in rising order; the first bit is the highest.
inline unsigned tii_pattern(unsigned main) {
    unsigned seen = 0;
    for (unsigned word = 0; word < 256; ++word) {
        unsigned ones = 0;
        for (unsigned b = 0; b < 8; ++b) ones += (word >> b) & 1U;
        if (ones == 4 && seen++ == main) return word;
    }
    throw std::out_of_range("a TII main identifier goes from 0 to 69");
}

// The first carrier of each of the 16 pairs.
inline std::vector<int> tii_carriers(unsigned main, unsigned sub) {
    if (main >= kTiiMains || sub >= kTiiSubs) throw std::out_of_range("a TII identifier is main 0 to 69 and sub 0 to 23");
    const unsigned word = tii_pattern(main);
    std::vector<int> out;
    for (const int first : std::array<int, 4>{-768, -384, 1, 385}) {
        for (unsigned bit = 0; bit < 8; ++bit) {
            if (((word >> (7 - bit)) & 1U) != 0) out.push_back(first + 2 * static_cast<int>(sub) + 48 * static_cast<int>(bit));
        }
    }
    return out;
}

}  // namespace synwave::rf::dabmod

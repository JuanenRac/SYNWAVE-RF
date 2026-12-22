// =============================================================================
// SYNWAVE - tests/test_tx_permission_table.cpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
// Every combination of the transmit conditions: permission is given in exactly one of them.
#include "synwave/tx_permission.hpp"

#include <cstdio>
#include <initializer_list>

#define CHECK(condition) do { if (!(condition)) { std::printf("FAIL line %d\n", __LINE__); return 1; } } while (false)

namespace {

using synwave::rf::Conditions;
using synwave::rf::Tri;
using synwave::rf::transmit_permitted;

constexpr Tri kStates[3] = {Tri::Unknown, Tri::Bad, Tri::Good};

// What is not heard from, and what is heard to be bad, is decided at compile time too.
static_assert(!transmit_permitted(Conditions{}), "nothing known allows nothing");
static_assert(transmit_permitted(Conditions{true, Tri::Good, Tri::Good, Tri::Good, Tri::Good}), "everything good and armed allows transmission");
static_assert(!transmit_permitted(Conditions{false, Tri::Good, Tri::Good, Tri::Good, Tri::Good}), "not armed allows nothing");

}  // namespace

int main() {
    int permitted = 0;
    int combinations = 0;
    for (int armed = 0; armed < 2; ++armed) {
        for (const Tri interlock : kStates) {
            for (const Tri clock : kStates) {
                for (const Tri amplifier : kStates) {
                    for (const Tri power : kStates) {
                        const Conditions c{armed == 1, interlock, clock, amplifier, power};
                        const bool all_good = armed == 1 && interlock == Tri::Good && clock == Tri::Good && amplifier == Tri::Good && power == Tri::Good;
                        CHECK(transmit_permitted(c) == all_good);
                        permitted += transmit_permitted(c) ? 1 : 0;
                        ++combinations;
                    }
                }
            }
        }
    }
    CHECK(combinations == 2 * 3 * 3 * 3 * 3);
    CHECK(permitted == 1);

    // One condition that is not good, whatever the others say, always stops it.
    const Conditions all{true, Tri::Good, Tri::Good, Tri::Good, Tri::Good};
    CHECK(transmit_permitted(all));
    for (const Tri not_good : {Tri::Unknown, Tri::Bad}) {
        Conditions c = all;
        c.interlock = not_good;
        CHECK(!transmit_permitted(c));
        c = all;
        c.clock = not_good;
        CHECK(!transmit_permitted(c));
        c = all;
        c.amplifier = not_good;
        CHECK(!transmit_permitted(c));
        c = all;
        c.power = not_good;
        CHECK(!transmit_permitted(c));
    }

    // The same answer every time for the same input.
    for (int repeat = 0; repeat < 3; ++repeat) CHECK(transmit_permitted(all));
    return 0;
}

// =============================================================================
// SYNWAVE - tests/test_tx_permission_table.cpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
// Every combination of the transmit conditions: permission is given only when all of them are good.
#include "synwave/tx_permission.hpp"

#include <cstdio>
#include <initializer_list>

#define CHECK(condition) do { if (!(condition)) { std::printf("FAIL line %d\n", __LINE__); return 1; } } while (false)

namespace {

using synwave::rf::Conditions;
using synwave::rf::Tri;
using synwave::rf::transmit_permitted;

constexpr Tri kStates[3] = {Tri::Unknown, Tri::Bad, Tri::Good};
constexpr Tri Conditions::* kFields[] = {&Conditions::interlock,     &Conditions::clock,
                                         &Conditions::amplifier,     &Conditions::power,
                                         &Conditions::mute_feedback, &Conditions::heartbeat,
                                         &Conditions::converter,     &Conditions::configuration,
                                         &Conditions::no_latched_fault, &Conditions::external_reference,
                                         &Conditions::remote_allowed};
constexpr int kFieldCount = 11;

constexpr Conditions everything_good() {
    Conditions c{true};
    for (Tri Conditions::* field : kFields) c.*field = Tri::Good;
    c.on_air_ordered = true;
    return c;
}

// What is not heard from, and what is heard to be bad, is decided at compile time too.
static_assert(!transmit_permitted(Conditions{}), "nothing known allows nothing");
static_assert(transmit_permitted(everything_good()), "everything good, armed and ordered allows transmission");

}  // namespace

int main() {
    int states = 1;
    for (int i = 0; i < kFieldCount; ++i) states *= 3;
    int permitted = 0;
    long combinations = 0;
    for (int flags = 0; flags < 16; ++flags) {
        for (int code = 0; code < states; ++code) {
            Conditions c;
            c.armed = (flags & 1) != 0;
            c.on_air_ordered = (flags & 2) != 0;
            c.reference_required = (flags & 4) != 0;
            c.order_is_local = (flags & 8) != 0;
            bool all_good = c.armed && c.on_air_ordered;
            int rest = code;
            for (int i = 0; i < kFieldCount; ++i) {
                c.*kFields[i] = kStates[rest % 3];
                rest /= 3;
                const bool counts = (c.reference_required || kFields[i] != &Conditions::external_reference) &&
                                    (!c.order_is_local || kFields[i] != &Conditions::remote_allowed);
                all_good = all_good && (!counts || c.*kFields[i] == Tri::Good);
            }
            CHECK(transmit_permitted(c) == all_good);
            permitted += transmit_permitted(c) ? 1 : 0;
            ++combinations;
        }
    }
    CHECK(combinations == 16L * states);
    // Armed and ordered: reference required or not (1 or 3 readings of it), local or remote (3 or 1 of the lock).
    CHECK(permitted == (1 + 3) * (1 + 3));

    // One condition that is not good, whatever the others say, always stops it.
    for (int i = 0; i < kFieldCount; ++i) {
        for (const Tri not_good : {kStates[0], kStates[1]}) {
            Conditions c = everything_good();
            c.*kFields[i] = not_good;
            CHECK(!transmit_permitted(c));
        }
    }
    return 0;
}

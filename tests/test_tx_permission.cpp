// =============================================================================
// SYNWAVE - tests/test_tx_permission.cpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
#include "synwave/tx_permission.hpp"

#include <cstdio>
#include <initializer_list>

#define CHECK(condition) do { if (!(condition)) { std::printf("FAIL line %d\n", __LINE__); return 1; } } while (false)

int main() {
    using synwave::rf::Conditions;
    using synwave::rf::Tri;
    using synwave::rf::transmit_permitted;
    CHECK(!transmit_permitted(Conditions{}));
    Conditions all{true, Tri::Good, Tri::Good, Tri::Good, Tri::Good, Tri::Good, Tri::Good, Tri::Good, Tri::Good, Tri::Good,
                   Tri::Good, true, true, false, Tri::Good};
    CHECK(!synwave::rf::reference_required_for(false, false));
    CHECK(synwave::rf::reference_required_for(true, false) && synwave::rf::reference_required_for(false, true));
    // The "local only" lock, set or unread, stops a remote order and not one given at the unit.
    for (const Tri lock : {Tri::Unknown, Tri::Bad}) {
        Conditions remote = all;
        remote.remote_allowed = lock;
        CHECK(!transmit_permitted(remote));
        remote.order_is_local = true;
        CHECK(transmit_permitted(remote));
    }
    CHECK(transmit_permitted(all));
    all.amplifier = Tri::Unknown;
    CHECK(!transmit_permitted(all));
    all.amplifier = Tri::Good;
    all.interlock = Tri::Bad;
    CHECK(!transmit_permitted(all));
    all.interlock = Tri::Good;
    all.armed = false;
    CHECK(!transmit_permitted(all));
    all.armed = true;
    all.on_air_ordered = false;
    CHECK(!transmit_permitted(all));
    CHECK(synwave::rf::ready_to_transmit(all));
    all.external_reference = Tri::Unknown;
    CHECK(!synwave::rf::ready_to_transmit(all));
    all.reference_required = false;
    CHECK(synwave::rf::ready_to_transmit(all));

    // Only a new order counts, and nothing comes back by itself.
    synwave::rf::TransmitGate gate;
    all.on_air_ordered = true;
    CHECK(!gate.update(all));  // held from before: not a new order
    all.on_air_ordered = false;
    CHECK(!gate.update(all));
    all.on_air_ordered = true;
    CHECK(gate.update(all));
    CHECK(gate.update(all));
    all.clock = Tri::Unknown;
    CHECK(!gate.update(all));
    all.clock = Tri::Good;
    CHECK(!gate.update(all));
    CHECK(!gate.update(all));
    all.on_air_ordered = false;
    CHECK(!gate.update(all));
    all.on_air_ordered = true;
    CHECK(gate.update(all));
    all.on_air_ordered = false;
    CHECK(!gate.update(all));
    return 0;
}

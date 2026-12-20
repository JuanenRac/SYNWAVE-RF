// =============================================================================
// SYNWAVE - include/synwave/tx_permission.hpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
#pragma once

namespace synwave::rf {

// What is known about one condition. Unknown is the value of anything not heard from.
enum class Tri { Unknown, Bad, Good };

struct Conditions {
    bool armed = false;
    Tri interlock = Tri::Unknown;
    Tri clock = Tri::Unknown;
    Tri amplifier = Tri::Unknown;
    Tri power = Tri::Unknown;
};

// The software side of the permission. The hardware interlock stays the last authority whatever this returns.
constexpr bool transmit_permitted(const Conditions& c) {
    return c.armed && c.interlock == Tri::Good && c.clock == Tri::Good && c.amplifier == Tri::Good && c.power == Tri::Good;
}

}  // namespace synwave::rf

// =============================================================================
// SYNWAVE - tests/test_tx_permission.cpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
#include "synwave/tx_permission.hpp"

#include <cstdio>

#define CHECK(condition) do { if (!(condition)) { std::printf("FAIL line %d\n", __LINE__); return 1; } } while (false)

int main() {
    using synwave::rf::Conditions;
    using synwave::rf::Tri;
    using synwave::rf::transmit_permitted;
    CHECK(!transmit_permitted(Conditions{}));
    Conditions all{true, Tri::Good, Tri::Good, Tri::Good, Tri::Good};
    CHECK(transmit_permitted(all));
    all.amplifier = Tri::Unknown;
    CHECK(!transmit_permitted(all));
    all.amplifier = Tri::Good;
    all.interlock = Tri::Bad;
    CHECK(!transmit_permitted(all));
    all.interlock = Tri::Good;
    all.armed = false;
    CHECK(!transmit_permitted(all));
    return 0;
}

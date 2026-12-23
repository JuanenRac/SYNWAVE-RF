// =============================================================================
// SYNWAVE - tests/test_seeded_properties.cpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
// Long sequences and random chains from fixed seeds: what must hold at every step. Logic only, nothing is switched.
#include "synwave/level_chain.hpp"
#include "synwave/tx_permission.hpp"

#include <cstdint>
#include <cstdio>

#define CHECK(condition) do { if (!(condition)) { std::printf("FAIL line %d\n", __LINE__); return 1; } } while (false)

namespace {

std::uint32_t next(std::uint32_t& state) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

// A level between `low` and `high` in steps of a tenth.
double pick(std::uint32_t& state, int low, int high) {
    return static_cast<double>(low * 10 + static_cast<int>(next(state) % static_cast<std::uint32_t>((high - low) * 10 + 1))) / 10.0;
}

int gate_sequences() {
    using namespace synwave::rf;
    std::uint32_t state = 4242;
    TransmitGate gate;
    Conditions c{true};
    bool before = false;
    bool withdrawn_while_ready = false;
    int rises = 0;
    for (int step = 0; step < 200000; ++step) {
        // mostly good, so that the gate does open from time to time
        const auto one = [&state] { return next(state) % 200 == 0 ? Tri::Bad : next(state) % 200 == 0 ? Tri::Unknown : Tri::Good; };
        c.interlock = one();
        c.clock = one();
        c.amplifier = one();
        c.power = one();
        c.mute_feedback = one();
        c.heartbeat = one();
        c.converter = one();
        c.configuration = one();
        c.no_latched_fault = one();
        c.external_reference = one();
        c.remote_allowed = one();
        c.armed = next(state) % 100 != 0;
        if (next(state) % 20 == 0) c.on_air_ordered = !c.on_air_ordered;
        const bool now = gate.update(c);
        CHECK(!now || transmit_permitted(c));
        if (now && !before) {
            CHECK(withdrawn_while_ready);
            ++rises;
        }
        if (before && ready_to_transmit(c) && c.on_air_ordered) CHECK(now);
        if (!ready_to_transmit(c)) withdrawn_while_ready = false;
        else if (!c.on_air_ordered) withdrawn_while_ready = true;
        else withdrawn_while_ready = false;
        before = now;
    }
    CHECK(rises > 100);
    return 0;
}

int random_chains() {
    using namespace synwave::rf;
    std::uint32_t state = 99;
    for (int round = 0; round < 2000; ++round) {
        ChainModel model;
        model.input_dbm = pick(state, -30, 10);
        model.input_tol_db = pick(state, 0, 3);
        const int stages = 1 + static_cast<int>(next(state) % 8);
        for (int i = 0; i < stages; ++i) {
            Stage stage;
            stage.gain_db = pick(state, -10, 30);
            stage.tol_db = pick(state, 0, 3);
            stage.max_in_dbm = pick(state, -10, 30);
            stage.sat_out_dbm = pick(state, -10, 50);
            model.stages.push_back(stage);
        }
        const auto reports = analyze(model);
        CHECK(reports.size() == model.stages.size());
        for (std::size_t i = 0; i < reports.size(); ++i) {
            const StageReport& r = reports[i];
            CHECK(r.out_low_dbm <= r.out_nominal_dbm && r.out_nominal_dbm <= r.out_high_dbm);
            CHECK(r.out_high_dbm <= model.stages[i].sat_out_dbm);
            CHECK(r.sigma_db >= 0.0 && r.overdrive_possible == (r.margin_db < 0.0));
            if (i > 0) CHECK(r.in_nominal_dbm == reports[i - 1].out_nominal_dbm && r.in_high_dbm == reports[i - 1].out_high_dbm);
        }
    }
    return 0;
}

}  // namespace

int main() {
    return gate_sequences() || random_chains() ? 1 : 0;
}

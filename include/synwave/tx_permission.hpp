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
    Tri mute_feedback = Tri::Unknown;       // the readings that confirm a mute agree and are valid
    Tri heartbeat = Tri::Unknown;           // of the supervisor
    Tri converter = Tri::Unknown;           // FPGA, converter and their link ready
    Tri configuration = Tri::Unknown;       // the approved configuration is the active one
    Tri no_latched_fault = Tri::Unknown;
    Tri external_reference = Tri::Unknown;  // counts only while `reference_required`
    bool reference_required = true;         // false only for a profile that can run on the internal oscillator
    bool on_air_ordered = false;            // an authorised order to transmit, separate from arming
    bool order_is_local = false;            // given at the unit itself
    Tri remote_allowed = Tri::Unknown;      // Good when the "local only" lock is read and not set
};

// A DAB or single-frequency profile needs the external reference; plain FM does not.
constexpr bool reference_required_for(bool dab, bool single_frequency) { return dab || single_frequency; }

// Every condition except the order itself.
constexpr bool ready_to_transmit(const Conditions& c) {
    return c.armed && c.interlock == Tri::Good && c.clock == Tri::Good && c.amplifier == Tri::Good && c.power == Tri::Good &&
           c.mute_feedback == Tri::Good && c.heartbeat == Tri::Good && c.converter == Tri::Good &&
           c.configuration == Tri::Good && c.no_latched_fault == Tri::Good &&
           (!c.reference_required || c.external_reference == Tri::Good) &&
           (c.order_is_local || c.remote_allowed == Tri::Good);
}

// The software side of the permission. The hardware interlock stays the last authority whatever this returns.
constexpr bool transmit_permitted(const Conditions& c) {
    return c.on_air_ordered && ready_to_transmit(c);
}

// Takes the order as a new one only: it has to be seen withdrawn while everything else is ready and then given. A lost
// condition drops the permission, and it does not come back by itself, not even with the order still held.
class TransmitGate {
public:
    constexpr bool update(const Conditions& c) {
        if (!ready_to_transmit(c)) {
            order_may_count_ = false;
            permitted_ = false;
        } else if (!c.on_air_ordered) {
            order_may_count_ = true;
            permitted_ = false;
        } else if (order_may_count_) {
            order_may_count_ = false;
            permitted_ = true;
        }
        return permitted_;
    }

private:
    bool order_may_count_ = false;
    bool permitted_ = false;
};

}  // namespace synwave::rf

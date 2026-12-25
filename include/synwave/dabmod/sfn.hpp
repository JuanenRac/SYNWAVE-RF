// =============================================================================
// SYNWAVE - include/synwave/dabmod/sfn.hpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
// Single frequency network timing in a file of samples, from the time stamp (TIST) of ETI(NI): the sample 0 of the output stands
// for a whole second (the pulse per second of a time reference) and each transmission frame starts at the instant inside the
// second that its stamp plus the offset of the site says. Which second it is, is not decided here. Nothing is transmitted.
#pragma once

#include <cmath>
#include <cstdint>
#include <optional>

#include "synwave/dabmod/tables.hpp"

namespace synwave::rf::dabmod {

constexpr std::int64_t kTicksPerSecond = 16384000;  // unit of TIST: 1 / 16.384 MHz

struct SfnSlot {
    std::uint64_t lead = 0;  // samples of silence to put before the frame
    bool mute = false;       // the frame itself is silence
};

class SfnScheduler {
public:
    SfnScheduler(unsigned oversample, double offset_us, bool mute_without_stamp)
        : rate_(static_cast<std::int64_t>(kElementaryRateHz) * oversample),
          ticks_per_sample_(kTicksPerSecond / rate_),
          offset_ticks_(static_cast<std::int64_t>(std::llround(offset_us * (kTicksPerSecond / 1e6)))),
          mute_(mute_without_stamp) {}

    // `tsta` is the stamp of the first logical frame of the transmission frame, `position` the samples before it.
    SfnSlot next(std::optional<std::uint32_t> tsta, std::uint64_t position) {
        SfnSlot slot;
        if (!tsta) {
            ++unstamped_;
            slot.mute = mute_;
            if (mute_) ++muted_;
            return slot;
        }
        std::int64_t ticks = (static_cast<std::int64_t>(*tsta) + offset_ticks_) % kTicksPerSecond;
        if (ticks < 0) ticks += kTicksPerSecond;
        const std::int64_t target = (ticks + ticks_per_sample_ / 2) / ticks_per_sample_ % rate_;
        std::int64_t delta = (target - static_cast<std::int64_t>(position % static_cast<std::uint64_t>(rate_)) + rate_) % rate_;
        // One sample either way is the rounding of the offset, not a jump of the stamps.
        if (anchored_ && (delta <= 1 || delta >= rate_ - 1)) delta = 0;
        if (anchored_ && delta != 0) ++jumps_;
        anchored_ = true;
        ++stamped_;
        slot.lead = static_cast<std::uint64_t>(delta);
        return slot;
    }

    std::uint64_t stamped() const { return stamped_; }
    std::uint64_t unstamped() const { return unstamped_; }
    std::uint64_t muted() const { return muted_; }
    std::uint64_t jumps() const { return jumps_; }

private:
    std::int64_t rate_, ticks_per_sample_, offset_ticks_;
    bool mute_, anchored_ = false;
    std::uint64_t stamped_ = 0, unstamped_ = 0, muted_ = 0, jumps_ = 0;
};

}  // namespace synwave::rf::dabmod

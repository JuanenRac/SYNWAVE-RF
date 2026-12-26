// =============================================================================
// SYNWAVE - tests/test_dabmod_sfn.cpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
// Time stamps of ETI(NI), the timing of a single frequency network in a file of samples, and TII in the null symbol.
// SIMULATED multiplexes; nothing is transmitted.

#include <algorithm>
#include <cmath>
#include <set>

#include "dabmod_support.hpp"
#include "synwave/dabmod/settings.hpp"
#include "synwave/dabmod/sfn.hpp"

using namespace dabtest;

namespace {

int stamps() {
    const Bytes fic(96, 0);
    for (const std::uint32_t value : {0U, 393216U, 16383999U}) {
        EtiFrame frame;
        std::string error;
        CHECK(read_eti_frame(write_eti(1, 0, fic, {}, {}, value).data(), frame, error));
        CHECK(frame.tsta.has_value() && *frame.tsta == value);
    }
    for (const std::uint32_t value : {0xFFFFFFU, 16384000U}) {
        EtiFrame frame;
        std::string error;
        CHECK(read_eti_frame(write_eti(1, 0, fic, {}, {}, value).data(), frame, error));
        CHECK(!frame.tsta.has_value());
    }
    return 0;
}

int schedule() {
    const std::uint64_t frame = 196608;  // 96 ms at 2.048 MS/s
    SfnScheduler s(1, 0.0, true);
    // 100 ms into the second: 204 800 samples of silence before the first frame.
    const SfnSlot first = s.next(1638400U, 0);
    CHECK(first.lead == 204800 && !first.mute);
    const SfnSlot second = s.next(1638400U + 1572864U, 204800 + frame);
    CHECK(second.lead == 0 && !second.mute && s.jumps() == 0);
    // No stamp: silence.
    CHECK(s.next(std::nullopt, 204800 + 2 * frame).mute);
    // A stamp 1 ms later than the grid: 2048 samples are put in and counted as a jump.
    const std::uint32_t late = (1638400U + 3 * 1572864U + 16384U) % 16384000U;
    CHECK(s.next(late, 204800 + 3 * frame).lead == 2048 && s.jumps() == 1);
    CHECK(s.stamped() == 3 && s.unstamped() == 1 && s.muted() == 1);

    // The offset moves the frame; a negative one wraps to the end of the second.
    CHECK(SfnScheduler(1, 1000.0, true).next(0U, 0).lead == 2048);
    CHECK(SfnScheduler(1, -1000.0, true).next(0U, 0).lead == 2048000 - 2048);
    CHECK(SfnScheduler(4, 1000.0, true).next(0U, 0).lead == 8192);
    // The phase is taken inside the second whatever the position is.
    CHECK(SfnScheduler(1, 0.0, true).next(0U, 2048000 * 3ULL + 10).lead == 2048000 - 10);
    // With the mute off an unstamped frame goes through.
    CHECK(!SfnScheduler(1, 0.0, false).next(std::nullopt, 0).mute);
    return 0;
}

int identification() {
    CHECK(tii_pattern(0) == 0x0FU && tii_pattern(1) == 0x17U && tii_pattern(69) == 0xF0U);
    std::set<unsigned> patterns;
    for (unsigned main = 0; main < kTiiMains; ++main) patterns.insert(tii_pattern(main));
    CHECK(patterns.size() == 70);
    CHECK(tii_carriers(0, 0).size() == 16);
    const std::vector<int> last = tii_carriers(69, 23);
    CHECK(*std::max_element(last.begin(), last.end()) == 385 + 46 + 48 * 3);
    for (const auto& bad : {std::pair<unsigned, unsigned>{70, 0}, {0, 24}}) {
        bool refused = false;
        try {
            tii_carriers(bad.first, bad.second);
        } catch (const std::out_of_range&) {
            refused = true;
        }
        CHECK(refused);
    }

    const Multiplex multiplex = make_multiplex(1, 16, mixed_channels(), 7);
    Settings plain;
    Settings named = plain;
    named.tii = true;
    named.tii_main = 12;
    named.tii_sub = 3;
    Modulator a(plain), b(named);
    std::vector<Sample> x, y;
    unsigned count = 0;
    for (const EtiFrame& frame : multiplex.frames) {
        const PushResult result = a.push(frame, x);
        CHECK(b.push(frame, y) == result);
        if (result != PushResult::Complete) continue;
        const Mode& m = mode(1);
        // Only the null symbol differs, and only every other transmission frame has TII.
        for (std::size_t i = m.null_length; i < x.size(); ++i) CHECK(x[i] == y[i]);
        const bool sends = count % 2 == 0;
        double energy = 0.0;
        for (std::size_t i = 0; i < m.null_length; ++i) {
            CHECK(x[i] == Sample(0.0F, 0.0F));
            energy += std::norm(y[i]);
        }
        CHECK(sends == (energy > 0.0));
        if (sends) {
            const InverseFft fft(m.fft);
            std::vector<std::complex<double>> f(m.fft);
            for (std::size_t t = 0; t < m.fft; ++t) f[t] = std::conj(std::complex<double>(y[m.null_length - m.fft + t]));
            fft.run(f);
            std::set<int> on;
            for (std::size_t n = 0; n < m.fft; ++n) {
                if (std::abs(f[n]) > 1.0) on.insert(n < m.fft / 2 ? static_cast<int>(n) : static_cast<int>(n) - static_cast<int>(m.fft));
            }
            std::set<int> expected;
            for (const int k : tii_carriers(12, 3)) expected.insert({k, k + 1});
            CHECK(on == expected);
            // Both carriers of a pair have the phase of the first one.
            for (const int k : tii_carriers(12, 3)) {
                const auto at = [&m](int c) { return c >= 0 ? static_cast<std::size_t>(c) : m.fft - static_cast<std::size_t>(-c); };
                CHECK(std::abs(f[at(k)] - f[at(k + 1)]) < 1e-2);
            }
        }
        ++count;
    }
    CHECK(count == 4);
    return 0;
}

// Several transmitters, each with a level and a delay: the null symbol is the sum of them.
int several() {
    const Multiplex multiplex = make_multiplex(1, 8, mixed_channels(), 7);
    Settings both;
    both.tii = true;
    both.tii_main = 12;
    both.tii_sub = 3;
    both.tii_more = {{40, 9, -6.0, 20.0}};
    Modulator modulator(both);
    std::vector<Sample> x;
    const Mode& m = mode(1);
    for (const EtiFrame& frame : multiplex.frames) {
        if (modulator.push(frame, x) == PushResult::Complete) break;
    }
    const InverseFft fft(m.fft);
    std::vector<std::complex<double>> f(m.fft);
    for (std::size_t t = 0; t < m.fft; ++t) f[t] = std::conj(std::complex<double>(x[m.null_length - m.fft + t]));
    fft.run(f);
    const double unit = both.level / std::sqrt(static_cast<double>(m.carriers)) * static_cast<double>(m.fft);
    const auto at = [&m](int c) { return c >= 0 ? static_cast<std::size_t>(c) : m.fft - static_cast<std::size_t>(-c); };
    for (const int k : tii_carriers(12, 3)) CHECK(std::abs(std::abs(f[at(k)]) / unit - 1.0) < 1e-3);
    for (const int k : tii_carriers(40, 9)) {
        CHECK(std::abs(std::abs(f[at(k)]) / unit - std::pow(10.0, -6.0 / 20.0)) < 1e-3);
        // The delay turns the upper carrier of a pair, 1 kHz higher, against the lower one (f holds the conjugate).
        const double step = std::arg(std::conj(f[at(k + 1)]) * f[at(k)]);
        CHECK(std::abs(-step / (2.0 * kPi * 1000.0) * -1e6 + 20.0) < 1e-2 || std::abs(step / (2.0 * kPi * 1000.0) * 1e6 - 20.0) < 1e-2);
    }
    return 0;
}

int switches() {
    Options o;
    CHECK(!o.sfn && o.sfn_mute && !o.tii && !o.cfr && !o.dpd && !o.measure);
    for (const char* key : {"sfn", "sfn_mute", "tii", "cfr", "dpd", "measure"}) {
        CHECK(set_option(o, key, "on").empty() && set_option(o, key, "off").empty());
        CHECK(!set_option(o, key, "yes").empty());
    }
    CHECK(set_option(o, "sfn_offset_us", "-12.5").empty() && o.sfn_offset_us == -12.5);
    CHECK(set_option(o, "tii_main", "69").empty() && !set_option(o, "tii_main", "70").empty() && o.tii_main == 69);
    CHECK(set_option(o, "tii_sub", "23").empty() && !set_option(o, "tii_sub", "1.5").empty() && o.tii_sub == 23);
    CHECK(set_option(o, "dpd_order", "7").empty() && !set_option(o, "dpd_order", "8").empty() && o.dpd_order == 7);
    CHECK(!set_option(o, "cfr_papr_db", "2").empty() && !set_option(o, "cfr_iterations", "0").empty());
    CHECK(!set_option(o, "pa_backoff_db", "0").empty() && !set_option(o, "measure_frames", "9").empty());
    CHECK(!set_option(o, "sfn_offset_us", "2000000").empty() && o.sfn_offset_us == -12.5);
    CHECK(o.window == 0 && !o.loop && o.tii_more.empty() && o.tii_level_db == 0.0 && o.tii_delay_us == 0.0);
    CHECK(set_option(o, "window", "64").empty() && o.window == 64 && !set_option(o, "window", "253").empty());
    CHECK(set_option(o, "loop", "on").empty() && o.loop && !set_option(o, "loop", "1").empty());
    CHECK(set_option(o, "tii_level_db", "-3").empty() && !set_option(o, "tii_level_db", "21").empty());
    CHECK(set_option(o, "tii_delay_us", "12.5").empty() && !set_option(o, "tii_delay_us", "1001").empty());
    CHECK(set_option(o, "tii_also", "1:2,3:4:-6:10").empty() && o.tii_more.size() == 2 && o.tii_more[1].delay_us == 10.0);
    CHECK(!set_option(o, "tii_also", "1:2,70:1").empty() && !set_option(o, "tii_also", "1").empty() && o.tii_more.size() == 2);
    return 0;
}

}  // namespace

int main() {
    if (stamps() != 0 || schedule() != 0 || identification() != 0 || several() != 0 || switches() != 0) return 1;
    std::puts("OK");
    return 0;
}

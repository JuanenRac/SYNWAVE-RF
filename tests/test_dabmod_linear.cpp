// =============================================================================
// SYNWAVE - tests/test_dabmod_linear.cpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
// Crest factor reduction, the SIMULATED amplifier, the predistorter and the measurements (PAPR, MER, mask), on a SIMULATED
// multiplex. Computed values in software only.

#include <cmath>

#include "dabmod_support.hpp"
#include "synwave/dabmod/dpd.hpp"
#include "synwave/dabmod/fir.hpp"
#include "synwave/dabmod/measure.hpp"

using namespace dabtest;

namespace {

constexpr unsigned kOs = 4;

std::vector<Sample> signal(const Settings& settings, const Multiplex& multiplex) {
    Modulator modulator(settings);
    std::vector<Sample> frame, out;
    for (const EtiFrame& f : multiplex.frames) {
        if (modulator.push(f, frame) != PushResult::Complete) continue;
        out.insert(out.end(), frame.begin(), frame.end());
    }
    return filter_signal(lowpass_taps(62 * settings.oversample + 1, 850000.0, 2048000.0 * settings.oversample, 5.65), out);
}

int run() {
    const Mode& m = mode(1);
    const Multiplex multiplex = make_multiplex(1, 8, mixed_channels(), 11);
    Settings settings;
    settings.oversample = kOs;
    const std::vector<Sample> ideal = signal(settings, multiplex);
    settings.cfr = true;
    settings.cfr_papr_db = 7.0;
    const std::vector<Sample> reduced = signal(settings, multiplex);
    CHECK(ideal.size() == 2 * m.frame_samples() * kOs && reduced.size() == ideal.size());

    const Papr before = measure_papr(ideal, m, kOs), after = measure_papr(reduced, m, kOs);
    const double mer_ideal = measure_mer(ideal, ideal, m, kOs), mer_reduced = measure_mer(ideal, reduced, m, kOs);
    const Mask mask_ideal = measure_mask(ideal, kOs), mask_reduced = measure_mask(reduced, kOs);
    std::printf("PAPR %.2f -> %.2f dB, MER %.2f -> %.2f dB, mask %.2f -> %.2f dB\n", before.p9999_db, after.p9999_db, mer_ideal,
                mer_reduced, mask_ideal.critical_area.margin_db, mask_reduced.critical_area.margin_db);
    CHECK(before.p9999_db > 9.0 && after.p9999_db < before.p9999_db - 1.5);
    CHECK(mer_ideal == 99.0 && mer_reduced > 20.0 && mer_reduced < 45.0);
    CHECK(mask_ideal.other_cases.passed && mask_reduced.other_cases.passed);

    AmplifierModel amplifier;
    amplifier.saturation = 0.2 * std::pow(10.0, 9.0 / 20.0);
    Predistorter none;
    CHECK(none.apply(Sample(0.1F, -0.2F)) == Sample(0.1F, -0.2F));
    Predistorter predistorter;
    CHECK(predistorter.train(reduced, amplifier, 9));
    std::vector<Sample> corrected = reduced;
    predistorter.apply_in_place(corrected);
    const std::vector<Sample> bare = amplifier.apply(reduced), linear = amplifier.apply(corrected);
    const double mer_bare = measure_mer(ideal, bare, m, kOs), mer_linear = measure_mer(ideal, linear, m, kOs);
    const Mask mask_bare = measure_mask(bare, kOs), mask_linear = measure_mask(linear, kOs);
    std::printf("amplifier: MER %.2f -> %.2f dB, mask %.2f -> %.2f dB\n", mer_bare, mer_linear, mask_bare.critical_area.margin_db,
                mask_linear.critical_area.margin_db);
    // Behind the corrected amplifier only what the crest factor reduction cost is left.
    CHECK(mer_linear > mer_bare + 2.0 && mer_linear > mer_reduced - 0.5);
    CHECK(mask_linear.other_cases.margin_db > mask_bare.other_cases.margin_db + 6.0);
    CHECK(!mask_bare.critical_area.passed && mask_linear.critical_area.margin_db > mask_bare.critical_area.margin_db + 20.0);
    // Nothing to learn from silence.
    Predistorter idle;
    CHECK(!idle.train(std::vector<Sample>(1000), amplifier, 5));
    CHECK(idle.apply(Sample(0.1F, 0.0F)) == Sample(0.1F, 0.0F));
    // Clipping the whole spectrum of a silent signal measures as nothing, without dividing by zero.
    CHECK(!measure_mask(std::vector<Sample>(ideal.size()), kOs).other_cases.passed);
    CHECK(measure_papr(std::vector<Sample>(), m, kOs).peak_db == 0.0);
    return 0;
}

}  // namespace

int main() {
    if (run() != 0) return 1;
    std::puts("OK");
    return 0;
}

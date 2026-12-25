// =============================================================================
// SYNWAVE - include/synwave/dabmod/measure.hpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
// Measurements on whole transmission frames of the modulator: peak to average power, modulation error ratio against the
// unimpaired signal, and the out-of-band spectrum mask of EN 300 401 clause 15.4 (both cases of figure 66), with levels in a
// 4 kHz band against the power of the block. Computed values on samples in memory, not a measurement of equipment.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <vector>

#include "synwave/dabmod/modulator.hpp"

namespace synwave::rf::dabmod {

struct Papr {
    double peak_db = 0.0;
    double p9999_db = 0.0;  // exceeded by one sample in 10 000
};

// Over the OFDM symbols of frames laid one after another; the null symbols are left out.
inline Papr measure_papr(const std::vector<Sample>& signal, const Mode& m, unsigned os) {
    const std::size_t frame = m.frame_samples() * os, null = m.null_length * os;
    std::vector<float> power;
    double total = 0.0;
    for (std::size_t at = 0; at + frame <= signal.size(); at += frame) {
        for (std::size_t i = at + null; i < at + frame; ++i) {
            power.push_back(std::norm(signal[i]));
            total += power.back();
        }
    }
    if (power.empty() || total <= 0.0) return {};
    std::sort(power.begin(), power.end());
    const double mean = total / static_cast<double>(power.size());
    const auto db = [mean](double p) { return 10.0 * std::log10(p / mean); };
    return {db(power.back()), db(power[(power.size() - 1) * 9999 / 10000])};
}

// Modulation error ratio in dB, at most 99. `ideal` is the signal as modulated, without filter or correction. One complex
// gain per carrier is fitted first, so that a linear filter or a change of level does not count as error.
inline double measure_mer(const std::vector<Sample>& ideal, const std::vector<Sample>& signal, const Mode& m, unsigned os) {
    const std::size_t size = m.fft * os, frame = m.frame_samples() * os;
    const InverseFft fft(size);
    const std::vector<int> carriers = frequency_interleaver(m);
    std::vector<std::complex<double>> s(size), r(size), cross(m.carriers);
    std::vector<double> ss(m.carriers, 0.0), rr(m.carriers, 0.0);
    for (std::size_t at = 0; at + frame <= std::min(ideal.size(), signal.size()); at += frame) {
        for (std::size_t l = 0; l < m.symbols; ++l) {
            const std::size_t start = at + m.null_length * os + l * m.symbol_length() * os + m.guard * os / 2;
            for (std::size_t t = 0; t < size; ++t) {
                s[t] = std::conj(std::complex<double>(ideal[start + t]));
                r[t] = std::conj(std::complex<double>(signal[start + t]));
            }
            fft.run(s);
            fft.run(r);
            for (std::size_t n = 0; n < m.carriers; ++n) {
                const int k = carriers[n];
                const std::size_t bin = k >= 0 ? static_cast<std::size_t>(k) : size - static_cast<std::size_t>(-k);
                const std::complex<double> a = std::conj(s[bin]), b = std::conj(r[bin]);
                cross[n] += b * std::conj(a);
                ss[n] += std::norm(a);
                rr[n] += std::norm(b);
            }
        }
    }
    double wanted = 0.0, error = 0.0;
    for (std::size_t n = 0; n < m.carriers; ++n) {
        if (ss[n] <= 0.0) continue;
        const double fitted = std::norm(cross[n]) / ss[n];
        wanted += fitted;
        error += std::max(0.0, rr[n] - fitted);
    }
    if (wanted <= 0.0) return 0.0;
    return error <= wanted * std::pow(10.0, -9.9) ? 99.0 : 10.0 * std::log10(wanted / error);
}

struct MaskResult {
    double margin_db = 0.0;  // limit minus level at the worst place; negative when the mask is exceeded
    double offset_hz = 0.0;
    bool passed = false;
};

struct Mask {
    MaskResult critical_area, other_cases;
    double checked_up_to_hz = 0.0;  // half the sample rate: the mask beyond it is not seen
};

// The limit in dB at a distance from the centre; nothing inside the block.
inline bool mask_limit(const std::array<std::array<double, 2>, 3>& points, double offset_hz, double& limit) {
    const double f = std::abs(offset_hz);
    if (f < points[0][0]) return false;
    limit = points[2][1];
    for (std::size_t i = 0; i + 1 < points.size(); ++i) {
        const auto [low, above] = points[i];
        const auto [high, below] = points[i + 1];
        if (f < high) {
            limit = high == low ? above : above + (below - above) * (f - low) / (high - low);
            break;
        }
    }
    return true;
}

inline Mask measure_mask(const std::vector<Sample>& signal, unsigned os) {
    constexpr std::array<std::array<double, 2>, 3> critical{{{770e3, -26}, {970e3, -71}, {1750e3, -106}}};
    constexpr std::array<std::array<double, 2>, 3> other{{{970e3, -26}, {970e3, -56}, {3000e3, -106}}};
    const std::size_t size = 2048 * static_cast<std::size_t>(os);  // bins of 1 kHz
    const InverseFft fft(size);
    std::vector<double> window(size), power(size, 0.0);
    for (std::size_t i = 0; i < size; ++i) window[i] = 0.5 - 0.5 * std::cos(2.0 * kPi * static_cast<double>(i) / static_cast<double>(size));
    std::vector<std::complex<double>> x(size);
    for (std::size_t at = 0; at + size <= signal.size(); at += size / 2) {
        for (std::size_t i = 0; i < size; ++i) x[i] = std::conj(std::complex<double>(signal[at + i])) * window[i];
        fft.run(x);
        for (std::size_t i = 0; i < size; ++i) power[(i + size / 2) % size] += std::norm(x[i]);
    }
    const auto hz = [size](std::size_t i) { return (static_cast<double>(i) - static_cast<double>(size / 2)) * 1000.0; };
    double total = 0.0;
    for (std::size_t i = 0; i < size; ++i) total += std::abs(hz(i)) <= 768e3 ? power[i] : 0.0;
    Mask out;
    out.checked_up_to_hz = static_cast<double>(size / 2) * 1000.0;
    if (total <= 0.0) return out;
    const auto judge = [&](const std::array<std::array<double, 2>, 3>& points) {
        MaskResult result{1e9, 0.0, false};
        for (std::size_t i = 0; i + 4 <= size; ++i) {
            const double centre = hz(i) + 1500.0;
            double limit = 0.0;
            if (!mask_limit(points, centre, limit)) continue;
            const double band = power[i] + power[i + 1] + power[i + 2] + power[i + 3];
            const double margin = limit - 10.0 * std::log10(std::max(band / total, 1e-30));
            if (margin < result.margin_db) result = {margin, centre, false};
        }
        result.passed = result.margin_db >= 0.0;
        return result;
    };
    out.critical_area = judge(critical);
    out.other_cases = judge(other);
    return out;
}

}  // namespace synwave::rf::dabmod

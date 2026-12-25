// =============================================================================
// SYNWAVE - include/synwave/dabmod/fir.hpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
// A linear phase low-pass filter for the complex samples: a sinc under a Kaiser window, with a gain of one at zero
// frequency. It cuts the sidelobes of the OFDM symbols outside the channel.
#pragma once

#include <cmath>
#include <complex>
#include <cstddef>
#include <vector>

namespace synwave::rf::dabmod {

// Modified Bessel function of the first kind and order zero, by its series.
inline double bessel_i0(double x) {
    double sum = 1.0, term = 1.0;
    for (int k = 1; k < 64; ++k) {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum += term;
        if (term < sum * 1e-17) break;
    }
    return sum;
}

// `taps` is odd; `cutoff_hz` is where the response is one half.
inline std::vector<double> lowpass_taps(std::size_t taps, double cutoff_hz, double rate_hz, double beta) {
    constexpr double pi = 3.141592653589793238462643383279502884;
    std::vector<double> h(taps, 0.0);
    const double middle = static_cast<double>(taps - 1) / 2.0;
    const double width = 2.0 * cutoff_hz / rate_hz;
    double total = 0.0;
    for (std::size_t n = 0; n < taps; ++n) {
        const double t = static_cast<double>(n) - middle;
        const double sinc = std::abs(t) < 0.5 ? width : std::sin(pi * width * t) / (pi * t);
        const double edge = middle > 0.0 ? t / middle : 0.0;
        h[n] = sinc * bessel_i0(beta * std::sqrt(1.0 - edge * edge)) / bessel_i0(beta);
        total += h[n];
    }
    for (double& v : h) v /= total;
    return h;
}

// Filters a stream given in blocks. The delay of (taps - 1) / 2 samples is taken out: the first call gives that many
// samples fewer, and flush() gives them at the end, so the output has the length of the input and the same timing.
class FirFilter {
public:
    explicit FirFilter(std::vector<double> taps)
        : taps_(std::move(taps)), history_(2 * taps_.size(), {0.0F, 0.0F}), skip_(delay()) {}

    std::size_t delay() const { return (taps_.size() - 1) / 2; }

    void process(const std::vector<std::complex<float>>& in, std::vector<std::complex<float>>& out) {
        out.clear();
        out.reserve(in.size());
        for (const std::complex<float>& sample : in) push(sample, out);
    }

    void flush(std::vector<std::complex<float>>& out) {
        out.clear();
        for (std::size_t i = 0; i < delay(); ++i) push({0.0F, 0.0F}, out);
    }

private:
    void push(std::complex<float> sample, std::vector<std::complex<float>>& out) {
        const std::size_t n = taps_.size();
        history_[at_] = history_[at_ + n] = sample;  // written twice, so a window of n samples is always contiguous
        at_ = (at_ + 1) % n;
        if (skip_ > 0) {
            --skip_;
            return;
        }
        double re = 0.0, im = 0.0;
        const std::complex<float>* window = history_.data() + at_;
        for (std::size_t i = 0; i < n; ++i) {
            re += taps_[i] * window[i].real();
            im += taps_[i] * window[i].imag();
        }
        out.emplace_back(static_cast<float>(re), static_cast<float>(im));
    }

    std::vector<double> taps_;
    std::vector<std::complex<float>> history_;
    std::size_t at_ = 0;
    std::size_t skip_;
};

// A whole signal through the filter at once, aligned with its input. Frames that follow one another have to be filtered as
// one signal: filtered one by one, the tail of each would be cut off and the step would show far from the channel.
inline std::vector<std::complex<float>> filter_signal(const std::vector<double>& taps, const std::vector<std::complex<float>>& in) {
    FirFilter filter(taps);
    std::vector<std::complex<float>> out, tail;
    filter.process(in, out);
    filter.flush(tail);
    out.insert(out.end(), tail.begin(), tail.end());
    return out;
}

}  // namespace synwave::rf::dabmod

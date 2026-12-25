// =============================================================================
// SYNWAVE - include/synwave/dabmod/fir.hpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
// A linear phase low-pass filter for the complex samples: a sinc under a Kaiser window, with a gain of one at zero
// frequency. It cuts the sidelobes of the OFDM symbols outside the channel.
#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <type_traits>
#include <vector>

#include "synwave/dabmod/simd.hpp"

// The wider instructions of x86 are used when the processor that runs has them, whatever the build was made for.
#if defined(SYNWAVE_SIMD_SSE2) && (defined(__GNUC__) || defined(__clang__))
#define SYNWAVE_SIMD_AVX2 1
#include <immintrin.h>
#endif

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

namespace fir_detail {

// `x` holds interleaved I and Q. Output n is the sum of h[k] times the complex value n + k, for n below `count`; `x` holds
// count + taps - 1 values. A symmetric filter adds the two values that share a tap before the multiplication.
inline void run_four(const float* h, std::size_t taps, bool symmetric, const float* x, std::size_t count, float* out) {
    const std::size_t half = taps / 2, plain = symmetric ? half : taps;
    const auto group = [&](const float* in, float* to, auto blocks) {
        constexpr std::size_t kBlocks = decltype(blocks)::value;  // of two complex values each
        simd::F4 sum[kBlocks];
        for (std::size_t b = 0; b < kBlocks; ++b) sum[b] = simd::set1(0.0F);
        for (std::size_t k = 0; k < plain; ++k) {
            const simd::F4 tap = simd::set1(h[k]);
            const float* a = in + 2 * k;
            const float* z = in + 2 * (taps - 1 - k);
            for (std::size_t b = 0; b < kBlocks; ++b) {
                const simd::F4 v = symmetric ? simd::load(a + 4 * b) + simd::load(z + 4 * b) : simd::load(a + 4 * b);
                sum[b] = sum[b] + tap * v;
            }
        }
        if (symmetric && taps % 2 != 0) {
            const simd::F4 tap = simd::set1(h[half]);
            for (std::size_t b = 0; b < kBlocks; ++b) sum[b] = sum[b] + tap * simd::load(in + 2 * half + 4 * b);
        }
        for (std::size_t b = 0; b < kBlocks; ++b) simd::store(to + 4 * b, sum[b]);
    };
    std::size_t n = 0;
    for (; n + 8 <= count; n += 8) group(x + 2 * n, out + 2 * n, std::integral_constant<std::size_t, 4>{});
    for (; n + 2 <= count; n += 2) group(x + 2 * n, out + 2 * n, std::integral_constant<std::size_t, 1>{});
    if (n < count) {  // one value left: through the same operations, beside a zero
        std::vector<float> pad(2 * (taps + 1), 0.0F);
        std::copy(x + 2 * n, x + 2 * (n + taps), pad.begin());
        float two[4];
        group(pad.data(), two, std::integral_constant<std::size_t, 1>{});
        out[2 * n] = two[0];
        out[2 * n + 1] = two[1];
    }
}

#if defined(SYNWAVE_SIMD_AVX2)
__attribute__((target("avx2,fma"))) inline void run_eight(const float* h, std::size_t taps, const float* x, std::size_t count,
                                                          float* out) {
    std::size_t n = 0;
    for (; n + 16 <= count; n += 16) {
        const float* in = x + 2 * n;
        __m256 a = _mm256_setzero_ps(), b = a, c = a, d = a;
        for (std::size_t k = 0; k < taps; ++k) {
            const __m256 tap = _mm256_set1_ps(h[k]);
            a = _mm256_fmadd_ps(tap, _mm256_loadu_ps(in + 2 * k), a);
            b = _mm256_fmadd_ps(tap, _mm256_loadu_ps(in + 2 * k + 8), b);
            c = _mm256_fmadd_ps(tap, _mm256_loadu_ps(in + 2 * k + 16), c);
            d = _mm256_fmadd_ps(tap, _mm256_loadu_ps(in + 2 * k + 24), d);
        }
        _mm256_storeu_ps(out + 2 * n, a);
        _mm256_storeu_ps(out + 2 * n + 8, b);
        _mm256_storeu_ps(out + 2 * n + 16, c);
        _mm256_storeu_ps(out + 2 * n + 24, d);
    }
    while (n < count) {  // the rest four at a time through the same operations, the last ones beside zeros
        const std::size_t left = std::min<std::size_t>(4, count - n);
        std::vector<float> pad;
        const float* in = x + 2 * n;
        if (left < 4) {
            pad.assign(2 * (taps + 3), 0.0F);
            std::copy(in, in + 2 * (taps - 1 + left), pad.begin());
            in = pad.data();
        }
        __m256 a = _mm256_setzero_ps();
        for (std::size_t k = 0; k < taps; ++k) a = _mm256_fmadd_ps(_mm256_set1_ps(h[k]), _mm256_loadu_ps(in + 2 * k), a);
        float four[8];
        _mm256_storeu_ps(four, a);
        std::copy(four, four + 2 * left, out + 2 * n);
        n += left;
    }
}

inline bool processor_has_avx2() {
    static const bool has = __builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma");
    return has;
}
#endif

}  // namespace fir_detail

// Filters a stream given in blocks. The delay of (taps - 1) / 2 samples is taken out: the first call gives that many
// samples fewer, and flush() gives them at the end, so the output has the length of the input and the same timing.
class FirFilter {
public:
    explicit FirFilter(const std::vector<double>& taps) : taps_(taps.size()), buffer_(taps.size() - 1), skip_(delay()) {
        std::transform(taps.begin(), taps.end(), taps_.begin(), [](double v) { return static_cast<float>(v); });
        symmetric_ = true;
        for (std::size_t i = 0; i < taps.size() / 2; ++i) symmetric_ = symmetric_ && std::abs(taps[i] - taps[taps.size() - 1 - i]) < 1e-12;
    }

    std::size_t delay() const { return (taps_.size() - 1) / 2; }

    void process(const std::vector<std::complex<float>>& in, std::vector<std::complex<float>>& out) {
        const std::size_t keep = taps_.size() - 1;
        buffer_.resize(keep + in.size());
        std::copy(in.begin(), in.end(), buffer_.begin() + static_cast<std::ptrdiff_t>(keep));
        const std::size_t dropped = std::min(skip_, in.size());
        skip_ -= dropped;
        out.resize(in.size() - dropped);
        if (!out.empty()) {
            // A std::complex<float> is two floats in a row (C++ [complex.numbers.general]).
            const float* x = reinterpret_cast<const float*>(buffer_.data() + dropped);
            float* to = reinterpret_cast<float*>(out.data());
#if defined(SYNWAVE_SIMD_AVX2)
            if (fir_detail::processor_has_avx2()) {
                fir_detail::run_eight(taps_.data(), taps_.size(), x, out.size(), to);
            } else
#endif
            {
                fir_detail::run_four(taps_.data(), taps_.size(), symmetric_, x, out.size(), to);
            }
        }
        std::copy(buffer_.end() - static_cast<std::ptrdiff_t>(keep), buffer_.end(), buffer_.begin());
        buffer_.resize(keep);
    }

    void flush(std::vector<std::complex<float>>& out) {
        const std::vector<std::complex<float>> silence(delay());
        process(silence, out);
    }

private:
    std::vector<float> taps_;
    std::vector<std::complex<float>> buffer_;  // the last taps - 1 samples, and the block while it is filtered
    std::size_t skip_;
    bool symmetric_ = false;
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

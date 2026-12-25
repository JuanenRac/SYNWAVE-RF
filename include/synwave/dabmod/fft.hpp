// =============================================================================
// SYNWAVE - include/synwave/dabmod/fft.hpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
// Inverse Fourier transforms of a power of two of points, not scaled: x[t] = sum of X[k] exp(+j 2 pi k t / N).
// InverseFft is the plain one in double precision, for the measurements and as a reference. SplitIfft is the one of the
// modulator: single precision, real and imaginary parts in separate arrays, four values at a time.
#pragma once

#include <cmath>
#include <complex>
#include <cstddef>
#include <stdexcept>
#include <utility>
#include <vector>

#include "synwave/dabmod/simd.hpp"

namespace synwave::rf::dabmod {

constexpr double kPi = 3.141592653589793238462643383279502884;

// In place.
class InverseFft {
public:
    explicit InverseFft(std::size_t size) : size_(size), twiddle_(size / 2) {
        for (std::size_t i = 0; i < size / 2; ++i) twiddle_[i] = std::polar(1.0, 2.0 * kPi * static_cast<double>(i) / static_cast<double>(size));
    }
    void run(std::vector<std::complex<double>>& x) const {
        for (std::size_t i = 1, j = 0; i < size_; ++i) {
            std::size_t bit = size_ >> 1;
            for (; (j & bit) != 0; bit >>= 1) j ^= bit;
            j |= bit;
            if (i < j) std::swap(x[i], x[j]);
        }
        for (std::size_t length = 2; length <= size_; length <<= 1) {
            const std::size_t stride = size_ / length;
            for (std::size_t at = 0; at < size_; at += length) {
                for (std::size_t i = 0; i < length / 2; ++i) {
                    const std::complex<double> a = x[at + i];
                    const std::complex<double> b = x[at + i + length / 2] * twiddle_[i * stride];
                    x[at + i] = a + b;
                    x[at + i + length / 2] = a - b;
                }
            }
        }
    }

private:
    std::size_t size_;
    std::vector<std::complex<double>> twiddle_;
};

// Radix 4 without a reordering pass (Stockham), a last stage of radix 2 when the size asks for it. From 16 points on.
class SplitIfft {
public:
    explicit SplitIfft(std::size_t size) : size_(size), work_re_(size), work_im_(size) {
        if (size < 16 || (size & (size - 1)) != 0) throw std::invalid_argument("the size of the transform is a power of two from 16");
        for (std::size_t n = size; n >= 4; n /= 4) {
            const std::size_t m = n / 4;
            std::vector<float> w(6 * m);
            for (std::size_t p = 0; p < m; ++p) {
                for (std::size_t r = 1; r <= 3; ++r) {
                    const double angle = 2.0 * kPi * static_cast<double>(r * p) / static_cast<double>(n);
                    w[(2 * r - 2) * m + p] = static_cast<float>(std::cos(angle));
                    w[(2 * r - 1) * m + p] = static_cast<float>(std::sin(angle));
                }
            }
            twiddle_.push_back(std::move(w));
        }
    }

    std::size_t size() const { return size_; }

    // `re` and `im` hold `size()` values each and are replaced by the transform. Their storage may be exchanged with that
    // of the work arrays, so pointers into them do not survive the call.
    void run(std::vector<float>& re, std::vector<float>& im) {
        std::size_t stride = 1, stage = 0;
        for (std::size_t n = size_; n >= 4; n /= 4, stride *= 4, ++stage) {
            const float* w = twiddle_[stage].data();
            if (stride == 1) {
                first_stage(n / 4, w, re.data(), im.data(), work_re_.data(), work_im_.data());
            } else {
                middle_stage(n / 4, stride, w, re.data(), im.data(), work_re_.data(), work_im_.data());
            }
            re.swap(work_re_);
            im.swap(work_im_);
        }
        if (stride < size_) {  // two points are left in each group
            for (std::size_t q = 0; q < stride; q += 4) {
                const simd::F4 ar = simd::load(&re[q]), br = simd::load(&re[q + stride]);
                const simd::F4 ai = simd::load(&im[q]), bi = simd::load(&im[q + stride]);
                simd::store(&re[q], ar + br);
                simd::store(&re[q + stride], ar - br);
                simd::store(&im[q], ai + bi);
                simd::store(&im[q + stride], ai - bi);
            }
        }
    }

private:
    struct Butterfly {
        simd::F4 r0, r1, r2, r3, i0, i1, i2, i3;
    };
    // The four point transform of a, b, c, d, the last three results turned by w1, w2 and w3.
    static Butterfly butterfly(simd::F4 ar, simd::F4 br, simd::F4 cr, simd::F4 dr, simd::F4 ai, simd::F4 bi, simd::F4 ci,
                               simd::F4 di, simd::F4 w1r, simd::F4 w1i, simd::F4 w2r, simd::F4 w2i, simd::F4 w3r, simd::F4 w3i) {
        const simd::F4 sum_r = ar + cr, sum_i = ai + ci, dif_r = ar - cr, dif_i = ai - ci;
        const simd::F4 even_r = br + dr, even_i = bi + di, odd_r = br - dr, odd_i = bi - di;
        const simd::F4 t1r = dif_r - odd_i, t1i = dif_i + odd_r;  // (a - c) + j (b - d)
        const simd::F4 t2r = sum_r - even_r, t2i = sum_i - even_i;
        const simd::F4 t3r = dif_r + odd_i, t3i = dif_i - odd_r;  // (a - c) - j (b - d)
        Butterfly out;
        out.r0 = sum_r + even_r;
        out.i0 = sum_i + even_i;
        out.r1 = t1r * w1r - t1i * w1i;
        out.i1 = t1r * w1i + t1i * w1r;
        out.r2 = t2r * w2r - t2i * w2i;
        out.i2 = t2r * w2i + t2i * w2r;
        out.r3 = t3r * w3r - t3i * w3i;
        out.i3 = t3r * w3i + t3i * w3r;
        return out;
    }

    // Groups of one value: four butterflies at a time.
    static void first_stage(std::size_t m, const float* w, const float* xr, const float* xi, float* yr, float* yi) {
        for (std::size_t p = 0; p < m; p += 4) {
            const Butterfly b = butterfly(
                simd::load(xr + p), simd::load(xr + p + m), simd::load(xr + p + 2 * m), simd::load(xr + p + 3 * m),
                simd::load(xi + p), simd::load(xi + p + m), simd::load(xi + p + 2 * m), simd::load(xi + p + 3 * m),
                simd::load(w + p), simd::load(w + m + p), simd::load(w + 2 * m + p), simd::load(w + 3 * m + p),
                simd::load(w + 4 * m + p), simd::load(w + 5 * m + p));
            simd::store4(yr + 4 * p, b.r0, b.r1, b.r2, b.r3);
            simd::store4(yi + 4 * p, b.i0, b.i1, b.i2, b.i3);
        }
    }

    static void middle_stage(std::size_t m, std::size_t stride, const float* w, const float* xr, const float* xi, float* yr,
                             float* yi) {
        for (std::size_t p = 0; p < m; ++p) {
            const simd::F4 w1r = simd::set1(w[p]), w1i = simd::set1(w[m + p]), w2r = simd::set1(w[2 * m + p]),
                           w2i = simd::set1(w[3 * m + p]), w3r = simd::set1(w[4 * m + p]), w3i = simd::set1(w[5 * m + p]);
            const std::size_t a = stride * p, step = stride * m, to = 4 * stride * p;
            for (std::size_t q = 0; q < stride; q += 4) {
                const Butterfly b = butterfly(
                    simd::load(xr + a + q), simd::load(xr + a + step + q), simd::load(xr + a + 2 * step + q),
                    simd::load(xr + a + 3 * step + q), simd::load(xi + a + q), simd::load(xi + a + step + q),
                    simd::load(xi + a + 2 * step + q), simd::load(xi + a + 3 * step + q), w1r, w1i, w2r, w2i, w3r, w3i);
                simd::store(yr + to + q, b.r0);
                simd::store(yi + to + q, b.i0);
                simd::store(yr + to + stride + q, b.r1);
                simd::store(yi + to + stride + q, b.i1);
                simd::store(yr + to + 2 * stride + q, b.r2);
                simd::store(yi + to + 2 * stride + q, b.i2);
                simd::store(yr + to + 3 * stride + q, b.r3);
                simd::store(yi + to + 3 * stride + q, b.i3);
            }
        }
    }

    std::size_t size_;
    std::vector<float> work_re_, work_im_;
    std::vector<std::vector<float>> twiddle_;
};

}  // namespace synwave::rf::dabmod

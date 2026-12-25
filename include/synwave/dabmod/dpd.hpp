// =============================================================================
// SYNWAVE - include/synwave/dabmod/dpd.hpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
// A SIMULATED power amplifier and a digital predistorter trained against it. The amplifier is a model (Rapp amplitude curve
// with a phase shift that grows with the level, no memory), not a description of any real part. The predistorter is a
// memoryless polynomial of odd orders found by indirect learning with least squares (no iterations: neither has memory).
#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <utility>
#include <vector>

namespace synwave::rf::dabmod {

struct AmplifierModel {
    double saturation = 0.5635;  // amplitude, of full scale
    double smoothness = 2.0;     // Rapp p
    double phase_rad = 0.1745;   // phase shift far beyond saturation

    std::complex<float> apply(std::complex<float> x) const {
        const double r = std::abs(x) / saturation;
        const double gain = std::pow(1.0 + std::pow(r, 2.0 * smoothness), -0.5 / smoothness);
        const std::complex<double> y =
            std::complex<double>(x) * std::polar(gain, phase_rad * r * r / (1.0 + r * r));
        return std::complex<float>(y);
    }
    std::vector<std::complex<float>> apply(const std::vector<std::complex<float>>& in) const {
        std::vector<std::complex<float>> out;
        out.reserve(in.size());
        for (const auto& x : in) out.push_back(apply(x));
        return out;
    }
};

class Predistorter {
public:
    // Unit gain until trained.
    Predistorter() : coefficients_{1.0} {}

    std::complex<float> apply(std::complex<float> x) const {
        std::complex<double> v(x);
        const double r = std::abs(v);
        // Past the largest level seen in training the polynomial would run away, so the input is held there.
        if (r > limit_ && r > 0.0) v *= limit_ / r;
        const double q = std::norm(v) / (scale_ * scale_);
        std::complex<double> gain = 0.0;
        for (std::size_t k = coefficients_.size(); k-- > 0;) gain = gain * q + coefficients_[k];
        return std::complex<float>(v * gain);
    }
    void apply_in_place(std::vector<std::complex<float>>& block) const {
        for (auto& v : block) v = apply(v);
    }

    // `order` is odd, 3 to 11. The fit is the post inverse of the amplifier (indirect learning): drive it with the signal at
    // several levels and find what takes its output back to its input, over the levels the signal itself reaches. Returns
    // false when the fit could not be solved; the predistorter then keeps what it had.
    bool train(const std::vector<std::complex<float>>& x, const AmplifierModel& amplifier, unsigned order) {
        const std::size_t n = (order + 1) / 2;
        double reach = 0.0;
        for (const auto& sample : x) reach = std::max(reach, static_cast<double>(std::abs(sample)));
        std::vector<std::vector<std::complex<double>>> a(n, std::vector<std::complex<double>>(n + 1, 0.0));
        std::vector<std::complex<double>> phi(n);
        double seen = 0.0;
        for (const float drive : {1.0F, 1.25F, 1.5F, 2.0F}) {
            for (const auto& sample : x) {
                const std::complex<float> u = sample * drive;
                const std::complex<double> y(amplifier.apply(u));
                if (std::abs(y) > reach) continue;
                seen = std::max(seen, std::abs(y));
                const double q = std::norm(y) / (amplifier.saturation * amplifier.saturation);
                std::complex<double> term = y;
                for (std::size_t i = 0; i < n; ++i, term *= q) phi[i] = term;
                for (std::size_t i = 0; i < n; ++i) {
                    for (std::size_t j = 0; j < n; ++j) a[i][j] += std::conj(phi[i]) * phi[j];
                    a[i][n] += std::conj(phi[i]) * std::complex<double>(u);
                }
            }
        }
        std::vector<std::complex<double>> solution;
        if (!solve(a, solution)) return false;
        coefficients_ = std::move(solution);
        scale_ = amplifier.saturation;
        limit_ = seen;
        return true;
    }

private:
    // Gaussian elimination with partial pivoting on the augmented matrix.
    static bool solve(std::vector<std::vector<std::complex<double>>>& a, std::vector<std::complex<double>>& x) {
        const std::size_t n = a.size();
        for (std::size_t c = 0; c < n; ++c) {
            std::size_t pivot = c;
            for (std::size_t r = c + 1; r < n; ++r) {
                if (std::abs(a[r][c]) > std::abs(a[pivot][c])) pivot = r;
            }
            if (!(std::abs(a[pivot][c]) > 1e-30)) return false;
            std::swap(a[c], a[pivot]);
            for (std::size_t r = c + 1; r < n; ++r) {
                const std::complex<double> f = a[r][c] / a[c][c];
                for (std::size_t k = c; k <= n; ++k) a[r][k] -= f * a[c][k];
            }
        }
        x.assign(n, 0.0);
        for (std::size_t c = n; c-- > 0;) {
            std::complex<double> v = a[c][n];
            for (std::size_t k = c + 1; k < n; ++k) v -= a[c][k] * x[k];
            x[c] = v / a[c][c];
        }
        return true;
    }

    std::vector<std::complex<double>> coefficients_;  // of orders 1, 3, 5, ...
    double scale_ = 1.0, limit_ = 1e30;
};

}  // namespace synwave::rf::dabmod

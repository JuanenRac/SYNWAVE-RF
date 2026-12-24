// =============================================================================
// SYNWAVE - include/synwave/dabmod/output.hpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
// The formats of the I/Q files: interleaved I and Q, little-endian. A value beyond full scale is held at full scale and
// counted.
#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace synwave::rf::dabmod {

enum class Format { kCf32, kCs16, kCs8, kCu8 };

inline bool parse_format(const std::string& name, Format& out) {
    if (name == "cf32") out = Format::kCf32;
    else if (name == "cs16") out = Format::kCs16;
    else if (name == "cs8") out = Format::kCs8;
    else if (name == "cu8" || name == "iq" || name == "raw") out = Format::kCu8;
    else return false;
    return true;
}

// Appends the samples to `out`; returns how many I or Q values were held at full scale.
inline std::size_t encode_samples(const std::vector<std::complex<float>>& in, Format format, std::vector<std::uint8_t>& out) {
    std::size_t clipped = 0;
    const auto quantize = [&clipped](float value, float scale, float offset, float low, float high) {
        const float x = std::round(value * scale + offset);
        if (x < low || x > high) ++clipped;
        return static_cast<int>(std::clamp(x, low, high));
    };
    for (const std::complex<float>& sample : in) {
        for (const float v : {sample.real(), sample.imag()}) {
            if (format == Format::kCf32) {
                std::uint32_t word = 0;
                std::memcpy(&word, &v, 4);
                for (int b = 0; b < 4; ++b) out.push_back(static_cast<std::uint8_t>(word >> (8 * b)));
            } else if (format == Format::kCs16) {
                const auto x = static_cast<std::uint16_t>(quantize(v, 32768.0F, 0.0F, -32767.0F, 32767.0F));
                out.push_back(static_cast<std::uint8_t>(x));
                out.push_back(static_cast<std::uint8_t>(x >> 8));
            } else if (format == Format::kCs8) {
                out.push_back(static_cast<std::uint8_t>(quantize(v, 128.0F, 0.0F, -127.0F, 127.0F)));
            } else {
                out.push_back(static_cast<std::uint8_t>(quantize(v, 128.0F, 127.5F, 0.0F, 255.0F)));
            }
        }
    }
    return clipped;
}

}  // namespace synwave::rf::dabmod

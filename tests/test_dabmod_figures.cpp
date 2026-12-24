// =============================================================================
// SYNWAVE - tests/test_dabmod_figures.cpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
// The DAB modulator against figures printed in ETSI EN 300 401, and its FIR filter and sample formats.
#include <algorithm>
#include <cmath>

#include "dabmod_support.hpp"
#include "synwave/dabmod/fir.hpp"
#include "synwave/dabmod/output.hpp"

namespace {

using namespace dabtest;

int ones(std::uint32_t v) {
    int n = 0;
    for (; v != 0; v >>= 1) n += static_cast<int>(v & 1U);
    return n;
}

int standard_figures() {
    Prbs prbs;  // table 28: the first sixteen bits
    unsigned first = 0;
    for (int i = 0; i < 16; ++i) first = (first << 1) | prbs.next();
    CHECK(first == 0x07BE);

    for (unsigned pi = 1; pi <= 24; ++pi) {
        CHECK(ones(kPuncturing[pi - 1]) == static_cast<int>(8 + pi));
        if (pi > 1) CHECK((kPuncturing[pi - 2] & ~kPuncturing[pi - 1]) == 0);  // each rate keeps the bits of the one before
    }

    const std::array<std::size_t, 4> length{196608, 49152, 49152, 98304};  // table 38
    for (unsigned number = 1; number <= 4; ++number) {
        const Mode& m = mode(number);
        CHECK(m.number == number);
        CHECK(m.frame_samples() == length[number - 1]);
        CHECK(m.frame_bits() == m.cifs * (m.fic_coded_bits + kCifBits));
        CHECK(m.fic_symbols * m.symbol_bits() == m.cifs * m.fic_coded_bits);
        CHECK(fic_profile(m).input_bits() == m.fic_bytes * 8 && fic_profile(m).output_bits() == m.fic_coded_bits);
        const std::vector<int> table = frequency_interleaver(m);
        CHECK(table.size() == m.carriers);
        std::vector<int> sorted = table;
        std::sort(sorted.begin(), sorted.end());
        CHECK(std::adjacent_find(sorted.begin(), sorted.end()) == sorted.end());
        CHECK(sorted.front() == -static_cast<int>(m.carriers / 2) && sorted.back() == static_cast<int>(m.carriers / 2));
        CHECK(std::find(sorted.begin(), sorted.end(), 0) == sorted.end());
    }
    // Rows of tables 44 to 47 (n and k).
    const auto f1 = frequency_interleaver(mode(1)), f2 = frequency_interleaver(mode(2)), f3 = frequency_interleaver(mode(3)),
               f4 = frequency_interleaver(mode(4));
    CHECK(f1[0] == -513);
    CHECK(f2[9] == -85 && f2[12] == -113);
    CHECK(f3[11] == -21 && f3[13] == -48 && f3[191] == 5);
    CHECK(f4[9] == 299 && f4[13] == 271);

    // Tables 34 and 36: capacity units per 8 kbit/s of set A and per 32 kbit/s of set B.
    const std::array<std::size_t, 4> a{12, 8, 6, 4}, b{27, 21, 18, 15};  // wide, so no product is cut short
    for (unsigned level = 1; level <= 4; ++level) {
        for (std::size_t n = 1; n <= 228; ++n) {
            const auto set_a = eep_profile(static_cast<unsigned>(8 * n), false, level);
            if (a[level - 1] * n <= kCapacityUnits) {
                CHECK(set_a.has_value() && set_a->output_bits() == a[level - 1] * n * kCuBits && set_a->input_bits() == 192 * n);
            } else {
                CHECK(!set_a.has_value());
            }
        }
        for (std::size_t n = 1; n <= 57; ++n) {
            const auto set_b = eep_profile(static_cast<unsigned>(32 * n), true, level);
            if (b[level - 1] * n <= kCapacityUnits) {
                CHECK(set_b.has_value() && set_b->output_bits() == b[level - 1] * n * kCuBits);
            } else {
                CHECK(!set_b.has_value());
            }
        }
    }
    // Tables 30 and 31 against the sizes of table 6.
    for (const UepProfile& u : kUep) {
        const auto p = uep_profile(u.bitrate_kbps, u.level);
        CHECK(p.has_value() && p->input_bits() == u.bitrate_kbps * 24U && p->output_bits() == u.size_cu * kCuBits);
    }
    CHECK(uep_profile(32, 5)->output_bits() == 16 * 64 && uep_profile(128, 3)->output_bits() == 96 * 64);
    CHECK(uep_profile(384, 1)->output_bits() == 416 * 64);
    CHECK(!uep_profile(56, 1) && !uep_profile(320, 3));
    const std::uint8_t check[9] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    CHECK(crc16(check, 9) == 0xD64E);
    return 0;
}

int transform() {
    const std::size_t size = 64;
    std::mt19937 source(3);
    std::vector<std::complex<double>> x(size);
    for (auto& v : x) v = {static_cast<double>(source() % 1000) - 500.0, static_cast<double>(source() % 1000) - 500.0};
    std::vector<std::complex<double>> y = x;
    InverseFft(size).run(y);
    for (std::size_t t = 0; t < size; ++t) {
        std::complex<double> sum;
        for (std::size_t k = 0; k < size; ++k) sum += x[k] * std::polar(1.0, 2.0 * kPi * static_cast<double>(k * t % size) / static_cast<double>(size));
        CHECK(std::abs(sum - y[t]) < 1e-6);
    }
    return 0;
}

double response_db(const std::vector<double>& h, double frequency_hz, double rate_hz) {
    std::complex<double> sum;
    for (std::size_t n = 0; n < h.size(); ++n) sum += h[n] * std::polar(1.0, -2.0 * kPi * frequency_hz / rate_hz * static_cast<double>(n));
    return 20.0 * std::log10(std::abs(sum) + 1e-12);
}

int filter() {
    for (const unsigned os : {1U, 2U, 4U}) {
        const double rate = 2048000.0 * os;
        const auto h = lowpass_taps(62 * os + 1, 850000.0, rate, 5.65);
        for (std::size_t n = 0; n < h.size(); ++n) CHECK(std::fabs(h[n] - h[h.size() - 1 - n]) < 1e-12);
        for (double f = 0.0; f <= 770000.0; f += 5000.0) CHECK(std::fabs(response_db(h, f, rate)) < 0.05);
        for (double f = 930000.0; f <= rate / 2.0; f += 5000.0) CHECK(response_db(h, f, rate) < -55.0);
    }
    // The same stream in blocks of any size gives the same samples, as many as went in and not delayed.
    const auto h = lowpass_taps(31, 850000.0, 2048000.0, 5.65);
    std::vector<Sample> in(1000), whole, part, pieces;
    std::mt19937 source(9);
    for (auto& v : in) v = Sample(static_cast<float>(source() % 100) / 100.0F, static_cast<float>(source() % 100) / 100.0F);
    FirFilter one(h), many(h);
    one.process(in, whole);
    one.flush(part);
    whole.insert(whole.end(), part.begin(), part.end());
    for (std::size_t at = 0; at < in.size();) {
        const std::size_t step = std::min<std::size_t>(1 + source() % 40, in.size() - at);
        std::vector<Sample> block(in.begin() + static_cast<std::ptrdiff_t>(at), in.begin() + static_cast<std::ptrdiff_t>(at + step));
        many.process(block, part);
        pieces.insert(pieces.end(), part.begin(), part.end());
        at += step;
    }
    many.flush(part);
    pieces.insert(pieces.end(), part.begin(), part.end());
    CHECK(whole.size() == in.size() && pieces == whole);
    // An impulse comes out centred where it went in.
    std::vector<Sample> impulse(101, Sample(0.0F, 0.0F)), out;
    impulse[50] = Sample(1.0F, 0.0F);
    FirFilter centred(h);
    centred.process(impulse, out);
    centred.flush(part);
    out.insert(out.end(), part.begin(), part.end());
    CHECK(out.size() == impulse.size());
    CHECK(std::fabs(out[50].real() - static_cast<float>(h[15])) < 1e-7F && std::fabs(out[40].real() - out[60].real()) < 1e-7F);
    return 0;
}

int formats() {
    const std::vector<Sample> samples{Sample(0.5F, -0.5F), Sample(2.0F, -2.0F)};
    std::vector<std::uint8_t> out;
    CHECK(encode_samples(samples, Format::kCs16, out) == 2);
    CHECK((out == std::vector<std::uint8_t>{0x00, 0x40, 0x00, 0xC0, 0xFF, 0x7F, 0x01, 0x80}));
    out.clear();
    CHECK(encode_samples(samples, Format::kCu8, out) == 2);
    CHECK((out == std::vector<std::uint8_t>{192, 64, 255, 0}));
    out.clear();
    CHECK(encode_samples(samples, Format::kCs8, out) == 2);
    CHECK((out == std::vector<std::uint8_t>{64, 0xC0, 127, 0x81}));
    out.clear();
    CHECK(encode_samples(samples, Format::kCf32, out) == 0);
    CHECK(out.size() == 16 && out[3] == 0x3F && out[7] == 0xBF);
    Format f = Format::kCf32;
    CHECK(parse_format("cu8", f) && f == Format::kCu8 && !parse_format("wav", f));
    return 0;
}

}  // namespace

int main() {
    CHECK(standard_figures() == 0);
    CHECK(transform() == 0);
    CHECK(filter() == 0);
    CHECK(formats() == 0);
    std::printf("PASS\n");
    return 0;
}

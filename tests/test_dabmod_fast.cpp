// =============================================================================
// SYNWAVE - tests/test_dabmod_fast.cpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
// The fast parts of the modulator against plain versions written here or kept for this: the single precision transform, the
// filter in its two widths, the coder that takes eight bits at a time and the time interleaver on whole words. Also built
// with SYNWAVE_DABMOD_NO_SIMD. SIMULATED random data.
#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>

#include "dabmod_support.hpp"
#include "synwave/dabmod/fir.hpp"

using namespace dabtest;

namespace {

int transforms() {
    std::mt19937 source(21);
    for (std::size_t size = 16; size <= 8192; size *= 2) {
        SplitIfft fast(size);
        const InverseFft plain(size);
        for (int round = 0; round < 2; ++round) {  // a second time: the work arrays have changed places
            std::vector<float> re(size), im(size);
            std::vector<std::complex<double>> x(size);
            for (std::size_t i = 0; i < size; ++i) {
                re[i] = static_cast<float>(static_cast<int>(source() % 2001) - 1000) / 1000.0F;
                im[i] = static_cast<float>(static_cast<int>(source() % 2001) - 1000) / 1000.0F;
                x[i] = {re[i], im[i]};
            }
            plain.run(x);
            fast.run(re, im);
            double error = 0.0, total = 0.0;
            for (std::size_t i = 0; i < size; ++i) {
                error += std::norm(x[i] - std::complex<double>(re[i], im[i]));
                total += std::norm(x[i]);
            }
            CHECK(error < total * 1e-12);
        }
    }
    for (const std::size_t bad : {std::size_t{8}, std::size_t{48}}) {
        bool refused = false;
        try {
            const SplitIfft never(bad);
        } catch (const std::invalid_argument&) {
            refused = true;
        }
        CHECK(refused);
    }
    return 0;
}

// Output n is the sum of h[k] times value n + k.
bool close(const std::vector<float>& h, const std::vector<float>& x, const std::vector<float>& out, std::size_t count) {
    for (std::size_t n = 0; n < 2 * count; ++n) {
        double sum = 0.0;
        for (std::size_t k = 0; k < h.size(); ++k) sum += static_cast<double>(h[k]) * x[n + 2 * k];
        if (std::fabs(sum - out[n]) > 2e-5) return false;
    }
    return out[2 * count] == 7.0F;  // nothing written past the end
}

int filters() {
    std::mt19937 source(22);
    for (const std::size_t taps : {std::size_t{3}, std::size_t{31}, std::size_t{63}, std::size_t{249}}) {
        const std::vector<double> design = lowpass_taps(taps, 850000.0, 2048000.0, 5.65);
        std::vector<float> h(taps);
        std::transform(design.begin(), design.end(), h.begin(), [](double v) { return static_cast<float>(v); });
        for (const bool symmetric : {true, false}) {
            if (!symmetric) h.front() += 0.25F;
            for (std::size_t count = 1; count <= 37; ++count) {
                std::vector<float> x(2 * (count + taps - 1)), out(2 * count + 1, 7.0F);
                for (float& v : x) v = static_cast<float>(static_cast<int>(source() % 2001) - 1000) / 1000.0F;
                fir_detail::run_four(h.data(), taps, symmetric, x.data(), count, out.data());
                CHECK(close(h, x, out, count));
#if defined(SYNWAVE_SIMD_AVX2)
                if (fir_detail::processor_has_avx2()) {
                    std::fill(out.begin(), out.end(), 7.0F);
                    fir_detail::run_eight(h.data(), taps, x.data(), count, out.data());
                    CHECK(close(h, x, out, count));
                }
#endif
            }
        }
    }
    return 0;
}

// The coder of clause 11 bit by bit.
Bits encode_plain(const Bytes& bytes, const Profile& profile) {
    constexpr std::array<unsigned, 4> generators{0133, 0171, 0145, 0133};
    Bits out;
    Prbs dispersal;
    unsigned window = 0;
    const std::size_t data = profile.input_bits();
    std::size_t run = 0, left = std::size_t{profile.blocks[0]} * 32;
    for (std::size_t i = 0; i < data + 6; ++i) {
        const unsigned bit = i < data ? (((bytes[i / 8] >> (7 - i % 8)) & 1U) ^ dispersal.next()) : 0U;
        window = (window >> 1) | (bit << 6);
        unsigned kept = 0xC;
        if (i < data) {
            while (left == 0) left = std::size_t{profile.blocks[++run]} * 32;
            --left;
            kept = (kPuncturing[profile.indices[run] - 1] >> (28 - 4 * (i % 8))) & 0xFU;
        }
        for (unsigned j = 0; j < 4; ++j) {
            if (((kept >> (3 - j)) & 1U) == 0) continue;
            unsigned v = window & generators[j];
            v ^= v >> 4;
            v ^= v >> 2;
            v ^= v >> 1;
            out.push_back(static_cast<std::uint8_t>(v & 1U));
        }
    }
    out.insert(out.end(), profile.padding_bits, 0);
    return out;
}

int coder() {
    std::vector<Profile> profiles{fic_profile(mode(1)), fic_profile(mode(3))};
    for (const UepProfile& u : kUep) profiles.push_back(*uep_profile(u.bitrate_kbps, u.level));
    for (unsigned level = 1; level <= 4; ++level) {
        for (const unsigned rate : {8U, 16U, 32U, 64U, 192U, 384U}) {
            if (const auto a = eep_profile(rate, false, level)) profiles.push_back(*a);
            if (const auto b = eep_profile(rate, true, level)) profiles.push_back(*b);
        }
    }
    profiles.push_back(*eep_profile(1824, false, 4));  // the longest input
    std::mt19937 source(23);
    for (const Profile& p : profiles) {
        const Bytes bytes = random_bytes(source, p.input_bits() / 8);
        Words words((p.output_bits() + 63) / 64 + 1, ~std::uint64_t{0});
        encode_words(bytes.data(), p, words.data());
        CHECK(words.back() == ~std::uint64_t{0});  // nothing written past the end
        CHECK(unpack(words.data(), p.output_bits()) == encode_plain(bytes, p));
    }
    return 0;
}

int interleaver() {
    static constexpr std::array<std::size_t, 16> delay{0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15};
    constexpr std::size_t words = 5;
    std::mt19937 source(24);
    TimeInterleaver interleaver;
    std::vector<Words> sent;
    for (std::size_t r = 0; r < 40; ++r) {
        Words in(words), out(words);
        for (auto& w : in) w = (std::uint64_t{source()} << 32) | source();
        sent.push_back(in);
        interleaver.next(in.data(), words, out.data());
        const Bits got = unpack(out.data(), words * 64);
        for (std::size_t i = 0; i < words * 64; ++i) {
            const std::size_t d = delay[i % 16];
            const unsigned want = r >= d ? unpack(sent[r - d].data(), words * 64)[i] : 0U;
            CHECK(got[i] == want);
        }
    }
    return 0;
}

}  // namespace

int main() {
    CHECK(transforms() == 0);
    CHECK(filters() == 0);
    CHECK(coder() == 0);
    CHECK(interleaver() == 0);
    std::printf("PASS (simd %s)\n", synwave::rf::dabmod::simd::kName);
    return 0;
}

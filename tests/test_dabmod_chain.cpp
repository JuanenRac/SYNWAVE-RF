// =============================================================================
// SYNWAVE - tests/test_dabmod_chain.cpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
// SIMULATED multiplexes through the modulator in the four transmission modes, with and without the FIR filter, and back:
// the FIC and every sub-channel have to come out byte for byte.
#include <algorithm>
#include <cmath>
#include <memory>

#include "dabmod_support.hpp"
#include "synwave/dabmod/fir.hpp"

namespace {

using namespace dabtest;

std::vector<Sample> modulate(const Multiplex& mux, const Settings& settings, std::size_t& frames) {
    Modulator modulator(settings);
    std::vector<Sample> all, one;
    frames = 0;
    for (const EtiFrame& frame : mux.frames) {
        const PushResult result = modulator.push(frame, one);
        if (result == PushResult::Rejected) std::printf("refused: %s\n", modulator.error().c_str());
        if (result == PushResult::Complete) {
            all.insert(all.end(), one.begin(), one.end());
            ++frames;
        }
    }
    return all;
}

int round_trip(unsigned number, unsigned oversample, bool filtered) {
    const Mode& m = mode(number);
    const std::vector<Channel> channels = mixed_channels();
    const unsigned count = 24;
    const Multiplex mux = make_multiplex(number, count, channels, 100 + number);
    const Settings settings{number, oversample, 0.2};
    std::size_t frames = 0;
    std::vector<Sample> samples = modulate(mux, settings, frames);
    CHECK(frames == count / m.cifs);
    CHECK(samples.size() == frames * m.frame_samples() * oversample);
    if (filtered) {
        FirFilter filter(lowpass_taps(62 * oversample + 1, 850000.0, 2048000.0 * oversample, 5.65));
        std::vector<Sample> out, tail;
        filter.process(samples, out);
        filter.flush(tail);
        out.insert(out.end(), tail.begin(), tail.end());
        CHECK(out.size() == samples.size());
        samples = out;
    }
    std::vector<Bits> fic_words;
    std::vector<Bits> cifs;
    for (std::size_t f = 0; f < frames; ++f) {
        const Bits bits = demodulate(m, samples.data() + f * m.frame_samples() * oversample, oversample);
        std::size_t at = 0;
        for (std::size_t c = 0; c < m.cifs; ++c, at += m.fic_coded_bits) {
            fic_words.emplace_back(bits.begin() + static_cast<std::ptrdiff_t>(at), bits.begin() + static_cast<std::ptrdiff_t>(at + m.fic_coded_bits));
        }
        for (std::size_t c = 0; c < m.cifs; ++c, at += kCifBits) {
            cifs.emplace_back(bits.begin() + static_cast<std::ptrdiff_t>(at), bits.begin() + static_cast<std::ptrdiff_t>(at + kCifBits));
        }
        CHECK(at == bits.size());
    }
    for (std::size_t r = 0; r < cifs.size(); ++r) CHECK(decode(fic_words[r].data(), fic_profile(m)) == mux.frames[r].fic);

    static constexpr std::array<std::size_t, 16> delay{0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15};
    std::vector<bool> used(kCifBits, false);
    for (std::size_t s = 0; s < channels.size(); ++s) {
        const Channel& c = channels[s];
        const auto profile = (c.tpl & 0x38U) == 0x10U ? uep_profile(c.kbps, (c.tpl & 7U) + 1)
                                                      : eep_profile(c.kbps, (c.tpl & 4U) != 0, (c.tpl & 3U) + 1);
        CHECK(profile.has_value());
        const std::size_t length = profile->output_bits(), start = c.sad * kCuBits;
        for (std::size_t i = 0; i < length; ++i) used[start + i] = true;
        for (std::size_t r = 0; r + 15 < cifs.size(); ++r) {
            Bits word(length);
            for (std::size_t i = 0; i < length; ++i) word[i] = cifs[r + delay[i % 16]][start + i];
            CHECK(decode(word.data(), *profile) == mux.frames[r].streams[s].data);
        }
    }
    // Clause 13: what no sub-channel uses carries the pseudo random sequence, by its place in the CIF.
    Prbs padding;
    for (std::size_t i = 0; i < kCifBits; ++i) {
        const unsigned want = padding.next();
        if (!used[i]) CHECK(cifs.front()[i] == want && cifs.back()[i] == want);
    }
    return 0;
}

int levels_and_alignment() {
    for (unsigned number = 1; number <= 4; ++number) {
        const Mode& m = mode(number);
        const Multiplex mux = make_multiplex(number, 10, mixed_channels(), 7, 3);  // starts at frame phase 3
        Modulator modulator(Settings{number, 1, 0.2});
        std::vector<Sample> samples;
        std::size_t waiting = 0, complete = 0;
        for (const EtiFrame& frame : mux.frames) {
            const PushResult result = modulator.push(frame, samples);
            waiting += result == PushResult::Waiting;
            if (result != PushResult::Complete) continue;
            ++complete;
            for (std::size_t i = 0; i < m.null_length; ++i) CHECK(samples[i] == Sample(0.0F, 0.0F));
            double power = 0.0;
            for (std::size_t i = m.null_length; i < samples.size(); ++i) power += std::norm(samples[i]);
            power /= static_cast<double>(samples.size() - m.null_length);
            CHECK(std::fabs(std::sqrt(power) - 0.2) < 0.004);
        }
        const std::size_t skipped = (m.cifs - 3 % m.cifs) % m.cifs;
        CHECK(waiting == skipped);
        CHECK(complete == (10 - skipped) / m.cifs);
    }
    return 0;
}

int refusals() {
    const std::vector<Channel> good = mixed_channels();
    std::vector<Sample> samples;
    const auto refused = [&](unsigned mode_number, const std::vector<Channel>& channels) {
        const Multiplex mux = make_multiplex(1, 1, channels, 5);
        Modulator modulator(Settings{mode_number, 1, 0.2});
        return modulator.push(mux.frames[0], samples) == PushResult::Rejected && !modulator.error().empty();
    };
    CHECK(!refused(1, good));
    CHECK(!refused(4, good));  // modes I and IV share the length of the FIC, so the mode may be chosen
    CHECK(refused(3, good));   // the FIC of mode III is longer
    CHECK(refused(1, {{1, 0, 0x22, 64}, {2, 47, 0x22, 64}}));   // overlap
    CHECK(refused(1, {{1, 0, 0x22, 64}, {1, 100, 0x22, 64}}));  // the same sub-channel twice
    CHECK(refused(1, {{1, 850, 0x22, 64}}));                    // past the end of the CIF
    CHECK(refused(1, {{1, 0, 0x10, 40}}));                      // no unequal protection for 40 kbit/s
    CHECK(refused(1, {{1, 0, 0x26, 40}}));                      // set B takes multiples of 32 kbit/s
    CHECK(refused(1, {{1, 0, 0x30, 64}}));                      // unknown type

    Multiplex mux = make_multiplex(1, 1, good, 5);
    EtiFrame frame;
    std::string error;
    Bytes damaged = mux.raw[0];
    damaged[2] ^= 1;
    CHECK(!read_eti_frame(damaged.data(), frame, error));
    damaged = mux.raw[0];
    damaged[9] ^= 1;  // the header
    CHECK(!read_eti_frame(damaged.data(), frame, error));
    damaged = mux.raw[0];
    damaged[60] ^= 1;  // the main stream
    CHECK(!read_eti_frame(damaged.data(), frame, error));
    damaged = mux.raw[0];
    damaged[5] &= 0x7F;  // no FIC
    CHECK(!read_eti_frame(damaged.data(), frame, error));
    return 0;
}

// After a jump of the frame phase the signal is the one of a fresh start: the time interleaver keeps nothing old.
int gap() {
    const std::vector<Channel> channels = mixed_channels();
    const Multiplex before = make_multiplex(1, 8, channels, 1), after = make_multiplex(1, 4, channels, 2, 0);
    Modulator used(Settings{1, 1, 0.2}), fresh(Settings{1, 1, 0.2});
    std::vector<Sample> a, b;
    for (std::size_t i = 0; i < 6; ++i) used.push(before.frames[i], a);
    PushResult last_used = PushResult::Pending, last_fresh = PushResult::Pending;
    for (const EtiFrame& frame : after.frames) {
        last_used = used.push(frame, a);
        last_fresh = fresh.push(frame, b);
    }
    CHECK(last_used == PushResult::Complete && last_fresh == PushResult::Complete);
    CHECK(a == b);
    return 0;
}

}  // namespace

int main() {
    for (unsigned number = 1; number <= 4; ++number) {
        CHECK(round_trip(number, 1, false) == 0);
        CHECK(round_trip(number, 1, true) == 0);
    }
    CHECK(round_trip(1, 2, true) == 0);
    CHECK(round_trip(3, 4, true) == 0);
    CHECK(levels_and_alignment() == 0);
    CHECK(refusals() == 0);
    CHECK(gap() == 0);
    std::printf("PASS\n");
    return 0;
}

// =============================================================================
// SYNWAVE - include/synwave/dabmod/modulator.hpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
// The DAB signal of ETSI EN 300 401 as complex baseband samples in memory, from ETI(NI) frames: common interleaved frames
// (clause 13), block partitioning, QPSK, frequency interleaving, differential modulation and OFDM (clause 14).
// It drives no device: nothing is transmitted.
// Optional: transmitter identification in the null symbol (mode I) and crest factor reduction by clipping and filtering.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "synwave/dabmod/coding.hpp"
#include "synwave/dabmod/eti.hpp"
#include "synwave/dabmod/tables.hpp"
#include "synwave/dabmod/tii.hpp"

namespace synwave::rf::dabmod {

using Sample = std::complex<float>;

constexpr double kPi = 3.141592653589793238462643383279502884;

// Inverse transform of a power of two of points, in place, not scaled: x[t] = sum of X[k] exp(+j 2 pi k t / N).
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

struct Settings {
    unsigned mode = 1;         // 1 to 4
    unsigned oversample = 1;   // 1, 2 or 4 times 2.048 MS/s
    double level = 0.2;        // RMS of the samples of an OFDM symbol, of full scale
    bool tii = false;          // transmitter identification, mode I only, every other transmission frame
    unsigned tii_main = 0, tii_sub = 0;
    bool cfr = false;          // crest factor reduction: clip each symbol, keep only the carriers, repeat
    double cfr_papr_db = 8.0;  // clipping level above the RMS
    unsigned cfr_iterations = 4;
};

enum class PushResult {
    Pending,   // the frame was taken; the transmission frame is not complete
    Complete,  // `samples` and `bits()` hold a transmission frame
    Waiting,   // not the first logical frame of a transmission frame: coded and interleaved, not sent
    Rejected,  // the frame cannot be modulated; nothing was taken, `error()` says why
};

// Takes ETI frames in order. A transmission frame starts where the frame phase is a multiple of the number of CIFs of the
// mode. After a gap in the frame phase the time interleaving starts again, as does a sub-channel that changes its place,
// size or protection.
class Modulator {
public:
    explicit Modulator(const Settings& settings)
        : settings_(settings), mode_(mode(settings.mode)), fft_(mode_.fft * settings.oversample),
          carriers_(frequency_interleaver(mode_)) {}

    const Mode& transmission_mode() const { return mode_; }
    const std::string& error() const { return error_; }
    // The bits of the symbols 2 to L of the last transmission frame, frame_bits() of them.
    const Bits& bits() const { return bits_; }
    std::size_t frame_samples() const { return mode_.frame_samples() * settings_.oversample; }
    // The time stamp and the frame phase of the first logical frame of the last transmission frame.
    std::optional<std::uint32_t> tsta() const { return tsta_; }
    unsigned first_phase() const { return first_phase_; }

    PushResult push(const EtiFrame& frame, std::vector<Sample>& samples) {
        std::vector<Plan> plan;
        if (!check(frame, plan)) return PushResult::Rejected;
        if (frame.phase != next_phase_ && started_) {
            channels_.clear();
            held_ = 0;
        }
        started_ = true;
        next_phase_ = (frame.phase + 1) % 8U;

        Bits cif(kCifBits);  // the padding of the capacity units no sub-channel uses (clause 13)
        Prbs padding;
        for (auto& bit : cif) bit = static_cast<std::uint8_t>(padding.next());
        std::map<unsigned, Channel> next;
        for (std::size_t s = 0; s < frame.streams.size(); ++s) {
            const Stream& stream = frame.streams[s];
            const Plan& p = plan[s];
            Channel channel;
            const auto found = channels_.find(stream.scid);
            if (found != channels_.end() && found->second.sad == stream.sad && found->second.tpl == stream.tpl &&
                found->second.bytes == stream.data.size()) {
                channel = std::move(found->second);
            }
            channel.sad = stream.sad;
            channel.tpl = stream.tpl;
            channel.bytes = stream.data.size();
            const Bits word = channel.interleaver.next(encode(stream.data.data(), p.profile));
            std::copy(word.begin(), word.end(), cif.begin() + static_cast<std::ptrdiff_t>(std::size_t{stream.sad} * kCuBits));
            next.emplace(stream.scid, std::move(channel));
        }
        channels_ = std::move(next);

        if (held_ == 0 && frame.phase % mode_.cifs != 0) return PushResult::Waiting;
        if (held_ == 0) {
            tsta_ = frame.tsta;
            first_phase_ = frame.phase;
        }
        fic_[held_] = encode(frame.fic.data(), fic_profile(mode_));
        cif_[held_] = std::move(cif);
        if (++held_ < mode_.cifs) return PushResult::Pending;
        held_ = 0;
        assemble();
        modulate(samples);
        return PushResult::Complete;
    }

private:
    struct Channel {
        unsigned sad = 0;
        unsigned tpl = 0;
        std::size_t bytes = 0;
        TimeInterleaver interleaver;
    };
    struct Plan {
        Profile profile;
    };

    bool refuse(std::string why) {
        error_ = std::move(why);
        return false;
    }

    // The protection profile of every stream, inside the CIF and not over another one.
    bool check(const EtiFrame& frame, std::vector<Plan>& plan) {
        // The FIC of mode III is longer than that of the others, so only modes I, II and IV can be chosen over MID.
        if (frame.fic.size() != mode_.fic_bytes) return refuse("the FIC of this frame does not fit the transmission mode");
        std::array<bool, kCapacityUnits> used{};
        std::array<bool, 64> ids{};
        for (const Stream& stream : frame.streams) {
            const std::string name = "sub-channel " + std::to_string(stream.scid) + ": ";
            if (stream.scid >= ids.size() || ids[stream.scid]) return refuse(name + "given twice");
            ids[stream.scid] = true;
            if (stream.data.empty() || stream.data.size() % 24 != 0) return refuse(name + "its bit rate is not a multiple of 8 kbit/s");
            const unsigned rate = static_cast<unsigned>(stream.data.size() / 3);
            std::optional<Profile> profile;
            // Table 6 of ETS 300 799: 0x10 to 0x17 unequal, 0x20 to 0x23 equal of set A, 0x24 to 0x27 of set B.
            if ((stream.tpl & 0x38U) == 0x10U) profile = uep_profile(rate, (stream.tpl & 0x07U) + 1);
            if ((stream.tpl & 0x38U) == 0x20U) profile = eep_profile(rate, (stream.tpl & 0x04U) != 0, (stream.tpl & 0x03U) + 1);
            if (!profile || profile->input_bits() != stream.data.size() * 8 || profile->output_bits() % kCuBits != 0) {
                return refuse(name + "there is no protection profile for its type and bit rate");
            }
            const std::size_t units = profile->output_bits() / kCuBits;
            if (stream.sad + units > kCapacityUnits) return refuse(name + "it does not fit in the CIF");
            for (std::size_t u = stream.sad; u < stream.sad + units; ++u) {
                if (used[u]) return refuse(name + "it overlaps another sub-channel");
                used[u] = true;
            }
            plan.push_back(Plan{*profile});
        }
        return true;
    }

    // Clause 14.4: the FIC codewords of the CIFs one after another, then the CIFs.
    void assemble() {
        bits_.clear();
        bits_.reserve(mode_.frame_bits());
        for (std::size_t c = 0; c < mode_.cifs; ++c) bits_.insert(bits_.end(), fic_[c].begin(), fic_[c].end());
        for (std::size_t c = 0; c < mode_.cifs; ++c) bits_.insert(bits_.end(), cif_[c].begin(), cif_[c].end());
    }

    void modulate(std::vector<Sample>& samples) const {
        const std::size_t k = mode_.carriers;
        const std::size_t os = settings_.oversample;
        const std::size_t size = mode_.fft * os;
        const std::size_t guard = mode_.guard * os;
        samples.assign(frame_samples(), Sample(0.0F, 0.0F));  // the null symbol stays at zero without TII
        std::vector<std::complex<double>> z(k);
        for (std::size_t n = 0; n < k; ++n) z[n] = std::polar(1.0, kPi / 2.0 * phase_reference_quarters(mode_, carriers_[n]));
        const double half = std::sqrt(0.5);
        const double scale = settings_.level / std::sqrt(static_cast<double>(k));
        std::vector<std::complex<double>> spectrum(size);
        // TII goes in the frames whose first logical frame has phase 0: every other transmission frame of mode I.
        if (settings_.tii && mode_.number == 1 && first_phase_ == 0) {
            std::fill(spectrum.begin(), spectrum.end(), std::complex<double>());
            for (const int c : tii_carriers(settings_.tii_main, settings_.tii_sub)) {
                const std::complex<double> value = std::polar(1.0, kPi / 2.0 * phase_reference_quarters(mode_, c));
                spectrum[bin(c, size)] = spectrum[bin(c + 1, size)] = value;
            }
            fft_.run(spectrum);
            const std::size_t length = mode_.null_length * os;
            for (std::size_t t = 0; t < length; ++t) {
                const std::complex<double> v = spectrum[(t + 2 * size - length) % size] * scale;
                samples[t] = Sample(static_cast<float>(v.real()), static_cast<float>(v.imag()));
            }
        }
        for (std::size_t l = 0; l < mode_.symbols; ++l) {
            if (l > 0) {
                const std::uint8_t* p = bits_.data() + (l - 1) * 2 * k;
                for (std::size_t n = 0; n < k; ++n) {
                    // QPSK (clause 14.5), then differential on the same carrier (clause 14.7).
                    z[n] *= std::complex<double>(p[n] != 0 ? -half : half, p[n + k] != 0 ? -half : half);
                }
            }
            std::fill(spectrum.begin(), spectrum.end(), std::complex<double>());
            for (std::size_t n = 0; n < k; ++n) spectrum[bin(carriers_[n], size)] = z[n];
            fft_.run(spectrum);
            if (settings_.cfr) reduce_crest(spectrum, scale);
            Sample* out = samples.data() + mode_.null_length * os + l * (size + guard);
            for (std::size_t t = 0; t < size + guard; ++t) {
                const std::complex<double> v = spectrum[(t + size - guard) % size] * scale;
                out[t] = Sample(static_cast<float>(v.real()), static_cast<float>(v.imag()));
            }
        }
    }

    static std::size_t bin(int carrier, std::size_t size) {
        return carrier >= 0 ? static_cast<std::size_t>(carrier) : size - static_cast<std::size_t>(-carrier);
    }

    // Iterative clipping and filtering of one useful symbol (before scaling): what the clipping puts outside the carriers is
    // removed, what it puts on them stays and costs modulation error ratio. The peaks grow back a little after each filter.
    void reduce_crest(std::vector<std::complex<double>>& x, double scale) const {
        const std::size_t size = x.size();
        const double limit = settings_.level * std::pow(10.0, settings_.cfr_papr_db / 20.0) / scale;
        std::vector<std::complex<double>> f(size), kept(size);
        for (unsigned it = 0; it < settings_.cfr_iterations; ++it) {
            for (std::size_t t = 0; t < size; ++t) {
                const double r = std::abs(x[t]);
                f[t] = std::conj(r > limit ? x[t] * (limit / r) : x[t]);
            }
            fft_.run(f);
            std::fill(kept.begin(), kept.end(), std::complex<double>());
            for (const int c : carriers_) kept[bin(c, size)] = std::conj(f[bin(c, size)]) / static_cast<double>(size);
            fft_.run(kept);
            x.swap(kept);
        }
    }

    Settings settings_;
    const Mode& mode_;
    InverseFft fft_;
    std::vector<int> carriers_;
    std::map<unsigned, Channel> channels_;
    std::array<Bits, 4> fic_{};
    std::array<Bits, 4> cif_{};
    Bits bits_;
    std::string error_;
    std::size_t held_ = 0;
    unsigned next_phase_ = 0;
    bool started_ = false;
    std::optional<std::uint32_t> tsta_;
    unsigned first_phase_ = 0;
};

}  // namespace synwave::rf::dabmod

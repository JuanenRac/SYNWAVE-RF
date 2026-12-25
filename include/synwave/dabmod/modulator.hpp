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
#include "synwave/dabmod/fft.hpp"
#include "synwave/dabmod/simd.hpp"
#include "synwave/dabmod/tables.hpp"
#include "synwave/dabmod/tii.hpp"

namespace synwave::rf::dabmod {

using Sample = std::complex<float>;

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
          re_(fft_.size()), im_(fft_.size()), words_(mode_.frame_bits() / 64) {
        const std::vector<int> carriers = frequency_interleaver(mode_);
        for (const int c : carriers) {
            carriers_.push_back(c);
            bins_.push_back(bin(c, fft_.size()));
            reference_.push_back(static_cast<std::uint8_t>(2 * phase_reference_quarters(mode_, c)));
        }
        for (auto& cif : cif_) cif.assign(kCifWords, 0);
        for (auto& fic : fic_) fic.assign(mode_.fic_coded_bits / 64, 0);
        // The padding of the capacity units no sub-channel uses (clause 13).
        padding_.assign(kCifWords, 0);
        Prbs padding;
        for (std::size_t i = 0; i < kCifBits; ++i) padding_[i / 64] |= std::uint64_t{padding.next()} << (63 - i % 64);
    }

    const Mode& transmission_mode() const { return mode_; }
    const std::string& error() const { return error_; }
    // The bits of the symbols 2 to L of the last transmission frame, frame_bits() of them.
    const Bits& bits() const {
        if (bits_.empty()) bits_ = unpack(words_.data(), mode_.frame_bits());
        return bits_;
    }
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

        cif_next_ = padding_;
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
            // A capacity unit is one word of 64 bits.
            const std::size_t units = p.profile.output_bits() / kCuBits;
            codeword_.resize(units);
            encode_words(stream.data.data(), p.profile, codeword_.data());
            channel.interleaver.next(codeword_.data(), units, cif_next_.data() + stream.sad);
            next.emplace(stream.scid, std::move(channel));
        }
        channels_ = std::move(next);

        if (held_ == 0 && frame.phase % mode_.cifs != 0) return PushResult::Waiting;
        if (held_ == 0) {
            tsta_ = frame.tsta;
            first_phase_ = frame.phase;
        }
        encode_words(frame.fic.data(), fic_profile(mode_), fic_[held_].data());
        cif_[held_].swap(cif_next_);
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
        auto to = words_.begin();
        for (std::size_t c = 0; c < mode_.cifs; ++c) to = std::copy(fic_[c].begin(), fic_[c].end(), to);
        for (std::size_t c = 0; c < mode_.cifs; ++c) to = std::copy(cif_[c].begin(), cif_[c].end(), to);
        bits_.clear();
    }

    void modulate(std::vector<Sample>& samples) {
        const std::size_t k = mode_.carriers;
        const std::size_t os = settings_.oversample;
        const std::size_t size = mode_.fft * os;
        const std::size_t guard = mode_.guard * os;
        samples.resize(frame_samples());
        std::fill(samples.begin(), samples.begin() + static_cast<std::ptrdiff_t>(mode_.null_length * os),
                  Sample(0.0F, 0.0F));  // the null symbol stays at zero without TII
        // Every carrier of the data symbols is one of the eight points at multiples of an eighth of a turn.
        std::array<float, 8> cosine{}, sine{};
        for (std::size_t q = 0; q < 8; ++q) {
            cosine[q] = static_cast<float>(std::cos(kPi / 4.0 * static_cast<double>(q)));
            sine[q] = static_cast<float>(std::sin(kPi / 4.0 * static_cast<double>(q)));
        }
        const float scale = static_cast<float>(settings_.level / std::sqrt(static_cast<double>(k)));
        // TII goes in the frames whose first logical frame has phase 0: every other transmission frame of mode I.
        if (settings_.tii && mode_.number == 1 && first_phase_ == 0) {
            clear_spectrum();
            for (const int c : tii_carriers(settings_.tii_main, settings_.tii_sub)) {
                const std::size_t q = 2 * phase_reference_quarters(mode_, c);
                re_[bin(c, size)] = re_[bin(c + 1, size)] = cosine[q];
                im_[bin(c, size)] = im_[bin(c + 1, size)] = sine[q];
            }
            fft_.run(re_, im_);
            const std::size_t length = mode_.null_length * os;
            for (std::size_t t = 0; t < length;) {
                const std::size_t from = (t + 2 * size - length) % size;
                const std::size_t count = std::min(length - t, size - from);
                emit(from, count, scale, samples.data() + t);
                t += count;
            }
        }
        const std::size_t symbol_words = mode_.symbol_bits() / 64, half_words = symbol_words / 2;
        phase_ = reference_;
        for (std::size_t l = 0; l < mode_.symbols; ++l) {
            if (l > 0) {
                const std::uint64_t* in_phase = words_.data() + (l - 1) * symbol_words;
                const std::uint64_t* quadrature = in_phase + half_words;
                for (std::size_t n = 0; n < k; ++n) {
                    // QPSK (clause 14.5), then differential on the same carrier (clause 14.7): the phase advances by an
                    // odd number of eighths of a turn, given by the two bits.
                    const unsigned i = static_cast<unsigned>(in_phase[n / 64] >> (63 - n % 64)) & 1U;
                    const unsigned q = static_cast<unsigned>(quadrature[n / 64] >> (63 - n % 64)) & 1U;
                    phase_[n] = static_cast<std::uint8_t>((phase_[n] + ((0x5731U >> (4 * (i + 2 * q))) & 0xFU)) & 7U);
                }
            }
            clear_spectrum();
            for (std::size_t n = 0; n < k; ++n) {
                re_[bins_[n]] = cosine[phase_[n]];
                im_[bins_[n]] = sine[phase_[n]];
            }
            fft_.run(re_, im_);
            if (settings_.cfr) reduce_crest(scale);
            Sample* out = samples.data() + mode_.null_length * os + l * (size + guard);
            emit(size - guard, guard, scale, out);
            emit(0, size, scale, out + guard);
        }
    }

    void clear_spectrum() {
        std::fill(re_.begin(), re_.end(), 0.0F);
        std::fill(im_.begin(), im_.end(), 0.0F);
    }

    // `count` points of the transform from `from` on, scaled, as samples.
    void emit(std::size_t from, std::size_t count, float scale, Sample* out) const {
        float* to = reinterpret_cast<float*>(out);  // a std::complex<float> is two floats in a row
        const simd::F4 factor = simd::set1(scale);
        std::size_t t = 0;
        for (; t + 4 <= count; t += 4) {
            simd::store2(to + 2 * t, simd::load(re_.data() + from + t) * factor, simd::load(im_.data() + from + t) * factor);
        }
        for (; t < count; ++t) out[t] = Sample(re_[from + t] * scale, im_[from + t] * scale);
    }

    static std::size_t bin(int carrier, std::size_t size) {
        return carrier >= 0 ? static_cast<std::size_t>(carrier) : size - static_cast<std::size_t>(-carrier);
    }

    // Iterative clipping and filtering of one useful symbol (before scaling): what the clipping puts outside the carriers is
    // removed, what it puts on them stays and costs modulation error ratio. The peaks grow back a little after each filter.
    void reduce_crest(float scale) {
        const std::size_t size = fft_.size();
        const float limit = static_cast<float>(settings_.level * std::pow(10.0, settings_.cfr_papr_db / 20.0)) / scale;
        const simd::F4 top = simd::set1(limit);
        kept_re_.resize(size);
        kept_im_.resize(size);
        for (unsigned it = 0; it < settings_.cfr_iterations; ++it) {
            for (std::size_t t = 0; t < size; t += 4) {
                const simd::F4 r = simd::load(&re_[t]), i = simd::load(&im_[t]);
                const simd::F4 factor = top / simd::max(simd::sqrt(r * r + i * i), top);  // 1 below the limit
                simd::store(&re_[t], r * factor);
                simd::store(&im_[t], i * factor);
            }
            fft_.run(im_, re_);  // with the parts exchanged, the inverse transform is the forward one
            std::fill(kept_re_.begin(), kept_re_.end(), 0.0F);
            std::fill(kept_im_.begin(), kept_im_.end(), 0.0F);
            const float share = 1.0F / static_cast<float>(size);
            for (const std::size_t b : bins_) {
                kept_re_[b] = re_[b] * share;
                kept_im_[b] = im_[b] * share;
            }
            re_.swap(kept_re_);
            im_.swap(kept_im_);
            fft_.run(re_, im_);
        }
    }

    static constexpr std::size_t kCifWords = kCifBits / 64;

    Settings settings_;
    const Mode& mode_;
    SplitIfft fft_;
    std::vector<float> re_, im_, kept_re_, kept_im_;  // one symbol: spectrum, then the transform of it
    std::vector<int> carriers_;
    std::vector<std::size_t> bins_;               // of each carrier in the transform, in the order of the QPSK symbols
    std::vector<std::uint8_t> reference_, phase_;  // of each carrier, in eighths of a turn
    std::map<unsigned, Channel> channels_;
    std::array<Words, 4> fic_{};
    std::array<Words, 4> cif_{};
    Words cif_next_, padding_, codeword_, words_;
    mutable Bits bits_;  // words_ one bit to a byte, made when asked for
    std::string error_;
    std::size_t held_ = 0;
    unsigned next_phase_ = 0;
    bool started_ = false;
    std::optional<std::uint32_t> tsta_;
    unsigned first_phase_ = 0;
};

}  // namespace synwave::rf::dabmod

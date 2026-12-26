// =============================================================================
// SYNWAVE - tools/dabmod.cpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
// synwave-dabmod: DAB modulator in software, from a file of ETI(NI) to a file of complex samples. It writes files only:
// no radio is opened and nothing is transmitted.

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#include "synwave/dabmod/dpd.hpp"
#include "synwave/dabmod/fir.hpp"
#include "synwave/dabmod/measure.hpp"
#include "synwave/dabmod/modulator.hpp"
#include "synwave/dabmod/output.hpp"
#include "synwave/dabmod/settings.hpp"
#include "synwave/dabmod/sfn.hpp"

namespace {

using namespace synwave::rf::dabmod;

constexpr const char* kUsage =
    "usage: synwave-dabmod INPUT.eti OUTPUT [options]\n"
    "  INPUT    ETI(NI), frames of 6144 bytes, - for stdin\n"
    "  OUTPUT   complex samples, .cf32, .cs16, .cs8 or .cu8 (.iq and .raw are cu8), - for stdout\n"
    "  --format cf32|cs16|cs8|cu8   when the name of the output does not say it\n"
    "  --mode 1|2|3|4               transmission mode I to IV (default: the one the ETI names)\n"
    "  --rate 2048000|4096000|8192000   sample rate (default 2048000)\n"
    "  --level X                    RMS of the signal, of full scale, 0.001 to 1 (default 0.2)\n"
    "  --cutoff HZ                  half power point of the FIR low-pass (default 850000)\n"
    "  --taps N                     odd length of the FIR, 3 to 1001 (default 63 times the oversampling)\n"
    "  --beta X                     Kaiser window of the FIR, 0 to 20 (default 5.65, about 60 dB)\n"
    "  --fir, --no-fir              the FIR filter on or off (default on)\n"
    "  --pairs FILE, --no-pairs     test vectors: the bits of each QPSK symbol, one hex digit per line (default off)\n"
    "  --iq-hex FILE, --no-iq-hex   test vectors: each sample as 8 hex digits, I then Q, before the filter (default off)\n"
    "  --report, --no-report        the report on stderr (default on)\n"
    "  --sfn, --no-sfn              place the frames by their time stamps (TIST); sample 0 is a whole second (default off)\n"
    "  --sfn-offset-us X            delay of this site added to the stamps, -1000000 to 1000000 (default 0)\n"
    "  --sfn-mute, --no-sfn-mute    silence for a frame without time stamp while sfn is on (default on)\n"
    "  --tii MAIN:SUB[:DB[:US]], --no-tii   transmitter identification, main 0 to 69, sub 0 to 23, mode I (default off);\n"
    "                               level and delay of the transmitter; give it again for further transmitters\n"
    "  --window N                   raised cosine between symbols, samples at 2.048 MS/s, 0 to half the guard (default 0)\n"
    "  --loop, --no-loop            time interleaving around the whole input, to play the output in a loop (default off)\n"
    "  --cfr, --no-cfr              crest factor reduction (default off); --cfr-papr-db 3 to 15 (8), --cfr-iterations (4)\n"
    "  --dpd, --no-dpd              predistortion for the SIMULATED amplifier (default off); --dpd-order (9)\n"
    "  --pa-backoff-db X, --pa-smoothness X, --pa-phase-deg X   the SIMULATED amplifier (9, 2, 10)\n"
    "  --measure, --no-measure      PAPR, MER and mask in the report (default off); --measure-frames 1 to 8 (2)\n"
    "  --config FILE                settings kept in a file of key = value lines (docs/examples/dabmod.conf); the\n"
    "                               command line overrides them\n"
    "A report in JSON is written to stderr. Exit code 0 with samples written, 1 without, 2 on a wrong call.\n";

struct Closer {
    void operator()(std::FILE* f) const {
        if (f != nullptr && f != stdin && f != stdout) std::fclose(f);
    }
};
using File = std::unique_ptr<std::FILE, Closer>;

File open_file(const std::string& name, bool write) {
    if (name == "-") {
#ifdef _WIN32
        _setmode(_fileno(write ? stdout : stdin), _O_BINARY);
#endif
        return File(write ? stdout : stdin);
    }
    return File(std::fopen(name.c_str(), write ? "wb" : "rb"));
}

int usage(const std::string& why) {
    std::fprintf(stderr, "synwave-dabmod: %s\n%s", why.c_str(), kUsage);
    return 2;
}

// The text of a whole file, or nothing when it cannot be read.
std::optional<std::string> read_text(const std::string& name) {
    const File in = open_file(name, false);
    if (!in) return std::nullopt;
    std::string text;
    char block[4096];
    for (std::size_t got = 0; (got = std::fread(block, 1, sizeof block, in.get())) > 0 && text.size() < 65536;) text.append(block, got);
    return text;
}

}  // namespace

int main(int argc, char** argv) {
    Options o;
    std::vector<std::string> names;
    // The settings file goes first, so that the command line wins wherever it is written.
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::strcmp(argv[i], "--config") != 0) continue;
        const std::string path = argv[i + 1];
        const std::optional<std::string> text = read_text(path);
        if (!text) return usage("cannot read " + path);
        const std::string why = read_settings(o, *text);
        if (!why.empty()) return usage(path + ", " + why);
        const std::filesystem::path folder = std::filesystem::path(path).parent_path();
        for (std::string* file : {&o.pairs_file, &o.iq_hex_file}) {
            if (!file->empty() && *file != "-") *file = (folder / *file).string();
        }
    }
    bool tii_given = false;  // the first --tii of the command line replaces what the settings file says
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            std::fputs(kUsage, stdout);
            return 0;
        }
        if (arg.size() < 2 || arg.compare(0, 2, "--") != 0) {
            names.push_back(arg);
            continue;
        }
        // Options and keys of the settings file have the same names, with - for _.
        const auto key_of = [](std::string name) {
            for (char& c : name) c = c == '-' ? '_' : c;
            return name;
        };
        bool switched = false;
        for (const std::string name : {"fir", "report", "sfn", "sfn-mute", "cfr", "dpd", "measure", "loop"}) {
            if (arg == "--" + name || arg == "--no-" + name) {
                set_option(o, key_of(name), arg == "--" + name ? "on" : "off");
                switched = true;
            }
        }
        if (switched) continue;
        if (arg == "--no-pairs" || arg == "--no-iq-hex" || arg == "--no-tii") {
            set_option(o, key_of(arg.substr(5)), "off");
            continue;
        }
        if (i + 1 >= argc) return usage(arg + " needs a value");
        const std::string value = argv[++i];
        if (arg == "--config") continue;
        if (arg == "--pairs" || arg == "--iq-hex") {
            const std::string key = arg == "--pairs" ? "pairs" : "iq_hex";
            set_option(o, key, "on");
            set_option(o, key + "_file", value);
            continue;
        }
        if (arg == "--tii") {
            TiiTransmitter transmitter;
            if (!parse_tii(value, transmitter)) return usage("--tii is MAIN:SUB[:LEVEL_DB[:DELAY_US]], main 0 to 69, sub 0 to 23");
            if (!tii_given) {
                o.tii_main = transmitter.main;
                o.tii_sub = transmitter.sub;
                o.tii_level_db = transmitter.level_db;
                o.tii_delay_us = transmitter.delay_us;
                o.tii_more.clear();
                tii_given = true;
            } else if (o.tii_more.size() < 32) {
                o.tii_more.push_back(transmitter);
            } else {
                return usage("too many transmitters");
            }
            set_option(o, "tii", "on");
            continue;
        }
        const std::string why = set_option(o, key_of(arg.substr(2)), value);
        if (!why.empty()) return usage(why);
    }
    if (names.size() != 2) return usage("an input and an output are needed");
    if (o.pairs && o.pairs_file.empty()) return usage("pairs is on and has no file");
    if (o.iq_hex && o.iq_hex_file.empty()) return usage("iq_hex is on and has no file");
    const std::string input = names[0], output = names[1];
    if (!o.format) {
        const std::size_t dot = output.find_last_of('.');
        Format f = Format::kCf32;
        if (dot == std::string::npos || !parse_format(output.substr(dot + 1), f)) return usage("say the format of the output with --format");
        o.format = f;
    }
    const double rate = static_cast<double>(kElementaryRateHz) * o.oversample;
    if (o.fir && o.cutoff >= rate / 2.0) return usage("the cutoff has to be under half the sample rate");

    const File in = open_file(input, false);
    if (!in) {
        std::fprintf(stderr, "synwave-dabmod: cannot read %s\n", input.c_str());
        return 1;
    }

    std::unique_ptr<Modulator> modulator;
    std::unique_ptr<FirFilter> filter;
    File out, pairs, iq_hex;
    std::vector<std::uint8_t> raw(kEtiFrameBytes), bytes;
    std::vector<Sample> samples, filtered;
    std::uint64_t eti_frames = 0, transmission_frames = 0, written = 0, clipped = 0, errored = 0;
    std::string error;
    bool failed = false;

    // The SIMULATED amplifier, the predistorter and what the measurements keep.
    AmplifierModel amplifier;
    amplifier.saturation = o.level * std::pow(10.0, o.pa_backoff_db / 20.0);
    amplifier.smoothness = o.pa_smoothness;
    amplifier.phase_rad = o.pa_phase_deg * kPi / 180.0;
    Predistorter predistorter;
    bool trained = false;
    std::unique_ptr<Modulator> reference;  // without crest factor reduction, for the measurements
    std::vector<double> taps_of_filter;
    std::vector<Sample> ideal, sent, reference_samples, corrected;
    std::unique_ptr<SfnScheduler> schedule;
    if (o.sfn) schedule = std::make_unique<SfnScheduler>(o.oversample, o.sfn_offset_us, o.sfn_mute);
    std::uint64_t position = 0, lead = 0;

    const auto filtered_whole = [&](const std::vector<Sample>& block) {
        return taps_of_filter.empty() ? block : filter_signal(taps_of_filter, block);
    };
    const auto write = [&](const std::vector<Sample>& block) {
        const std::vector<Sample>* what = &block;
        if (o.dpd) {
            corrected = block;
            predistorter.apply_in_place(corrected);
            what = &corrected;
        }
        bytes.clear();
        clipped += encode_samples(*what, *o.format, bytes);
        written += what->size();
        if (!bytes.empty() && std::fwrite(bytes.data(), 1, bytes.size(), out.get()) != bytes.size()) failed = true;
    };

    // With loop on the whole input is read first: what is sent is its whole transmission frames from the first that starts
    // one, and the time interleaver is primed with the last logical frames of that stretch.
    std::vector<EtiFrame> whole;
    std::size_t next_of_whole = 0;
    const auto read_frame = [&](EtiFrame& frame) {
        const std::size_t got = std::fread(raw.data(), 1, raw.size(), in.get());
        if (got == 0) return false;
        if (got != raw.size()) {
            error = "the input ends inside a frame";
            failed = true;
            return false;
        }
        if (!read_eti_frame(raw.data(), frame, error)) {
            failed = true;
            return false;
        }
        return true;
    };
    if (o.loop) {
        for (EtiFrame frame; read_frame(frame);) {
            if (whole.size() >= 100000) return usage("loop takes at most 100000 ETI frames");
            whole.push_back(std::move(frame));
        }
    }

    while (!failed) {
        EtiFrame frame;
        if (o.loop) {
            if (next_of_whole == whole.size()) break;
            frame = whole[next_of_whole++];
        } else if (!read_frame(frame)) {
            break;
        }
        ++eti_frames;
        errored += frame.error != 0xFF;
        if (!modulator) {
            const unsigned number_of_mode = o.mode != 0 ? o.mode : frame.mode;
            const Mode& m = mode(number_of_mode);
            if (o.fir) {
                const std::size_t taps = o.taps != 0 ? o.taps : 62 * o.oversample + 1;
                // A longer filter would carry one symbol into the next past what the guard interval absorbs.
                if ((taps - 1) / 2 > m.guard * o.oversample / 2) return usage("the FIR is too long for the guard interval of this mode");
                taps_of_filter = lowpass_taps(taps, o.cutoff, rate, o.beta);
                filter = std::make_unique<FirFilter>(taps_of_filter);
            }
            if (o.tii && number_of_mode != 1) return usage("TII is defined here for transmission mode I only");
            if (o.window > m.guard / 2) return usage("the window is longer than half the guard interval of this mode");
            Settings settings;
            settings.mode = number_of_mode;
            settings.oversample = o.oversample;
            settings.level = o.level;
            settings.tii = o.tii;
            settings.tii_main = o.tii_main;
            settings.tii_sub = o.tii_sub;
            settings.tii_level_db = o.tii_level_db;
            settings.tii_delay_us = o.tii_delay_us;
            settings.tii_more = o.tii_more;
            settings.window = o.window;
            if (o.measure) reference = std::make_unique<Modulator>(settings);
            settings.cfr = o.cfr;
            settings.cfr_papr_db = o.cfr_papr_db;
            settings.cfr_iterations = o.cfr_iterations;
            modulator = std::make_unique<Modulator>(settings);
            if (o.loop) {
                std::size_t first = 0;
                while (first < whole.size() && whole[first].phase % m.cifs != 0) ++first;
                const std::size_t usable = (whole.size() - first) / m.cifs * m.cifs;
                if (usable == 0) break;
                for (std::size_t i = 0; i < 15; ++i) {
                    // The fifteen logical frames before the first one, going round the stretch.
                    const EtiFrame& before = whole[first + (usable - 1 - (14 - i) % usable)];
                    if (!modulator->prime(before) || (reference && !reference->prime(before))) {
                        error = modulator->error();
                        failed = true;
                        break;
                    }
                }
                if (failed) break;
                whole.erase(whole.begin() + static_cast<std::ptrdiff_t>(first + usable), whole.end());
                next_of_whole = first;
                eti_frames = 0;
                errored = 0;
                continue;
            }
        }
        const PushResult result = modulator->push(frame, samples);
        if (reference) reference->push(frame, reference_samples);
        if (result == PushResult::Rejected) {
            error = modulator->error();
            failed = true;
            break;
        }
        if (result != PushResult::Complete) continue;
        if (!out) {
            out = open_file(output, true);
            if (o.pairs) pairs = open_file(o.pairs_file, true);
            if (o.iq_hex) iq_hex = open_file(o.iq_hex_file, true);
            if (!out || (o.pairs && !pairs) || (o.iq_hex && !iq_hex)) {
                error = "cannot write the output";
                failed = true;
                break;
            }
        }
        ++transmission_frames;
        if (o.dpd && !trained) {
            if (!predistorter.train(filtered_whole(samples), amplifier, o.dpd_order)) {
                error = "the predistorter could not be trained";
                failed = true;
                break;
            }
            trained = true;
        }
        if (reference && transmission_frames <= o.measure_frames) {
            ideal.insert(ideal.end(), reference_samples.begin(), reference_samples.end());
            sent.insert(sent.end(), samples.begin(), samples.end());
        }
        if (pairs) {
            const Mode& m = modulator->transmission_mode();
            const Bits& bits = modulator->bits();
            for (std::size_t l = 0; l + 1 < m.symbols; ++l) {
                for (std::size_t n = 0; n < m.carriers; ++n) {
                    const std::uint8_t* p = bits.data() + l * m.symbol_bits();
                    std::fprintf(pairs.get(), "%x\n", p[n] | (p[n + m.carriers] << 1));
                }
            }
        }
        if (iq_hex) {
            std::vector<std::uint8_t> words;
            encode_samples(samples, Format::kCs16, words);
            for (std::size_t at = 0; at + 4 <= words.size(); at += 4) {
                std::fprintf(iq_hex.get(), "%02x%02x%02x%02x\n", words[at + 1], words[at], words[at + 3], words[at + 2]);
            }
        }
        const auto feed = [&](const std::vector<Sample>& block) {
            position += block.size();
            if (filter) {
                filter->process(block, filtered);
                write(filtered);
            } else {
                write(block);
            }
        };
        if (schedule) {
            const SfnSlot slot = schedule->next(modulator->tsta(), position);
            lead += slot.lead;
            for (std::uint64_t left = slot.lead; left > 0;) {
                const std::vector<Sample> silence(static_cast<std::size_t>(left < 65536 ? left : 65536));
                left -= silence.size();
                feed(silence);
            }
            if (slot.mute) std::fill(samples.begin(), samples.end(), Sample(0.0F, 0.0F));
        }
        feed(samples);
    }
    if (filter && out && !failed) {
        filter->flush(filtered);
        write(filtered);
    }
    if (out && std::fflush(out.get()) != 0) failed = true;
    if (failed && error.empty()) error = "cannot write the output";
    if (!failed && transmission_frames == 0) {
        error = "no transmission frame: too few ETI frames from a frame phase that starts one";
        failed = true;
    }
    if (failed) std::fprintf(stderr, "synwave-dabmod: %s (ETI frame %llu)\n", error.c_str(), static_cast<unsigned long long>(eti_frames + 1));
    if (o.report) {
        std::fprintf(stderr,
                     "{\"mode\": %u, \"sample_rate_hz\": %.0f, \"eti_frames\": %llu, \"eti_frames_with_error_flag\": %llu, "
                     "\"transmission_frames\": %llu, \"samples\": %llu, \"clipped\": %llu",
                     modulator ? modulator->transmission_mode().number : 0U, rate, static_cast<unsigned long long>(eti_frames),
                     static_cast<unsigned long long>(errored), static_cast<unsigned long long>(transmission_frames),
                     static_cast<unsigned long long>(written), static_cast<unsigned long long>(clipped));
        if (schedule) {
            std::fprintf(stderr,
                         ", \"sfn\": {\"offset_us\": %.3f, \"stamped_frames\": %llu, \"unstamped_frames\": %llu, "
                         "\"muted_frames\": %llu, \"stamp_jumps\": %llu, \"silence_inserted_samples\": %llu}",
                         o.sfn_offset_us, static_cast<unsigned long long>(schedule->stamped()),
                         static_cast<unsigned long long>(schedule->unstamped()), static_cast<unsigned long long>(schedule->muted()),
                         static_cast<unsigned long long>(schedule->jumps()), static_cast<unsigned long long>(lead));
        }
        if (o.tii) {
            std::fprintf(stderr, ", \"tii\": {\"main_id\": %u, \"sub_id\": %u, \"transmitters\": %zu}", o.tii_main, o.tii_sub,
                         o.tii_more.size() + 1);
        }
        if (o.window != 0) std::fprintf(stderr, ", \"window\": %u", o.window);
        if (o.loop) std::fputs(", \"loop\": true", stderr);
        if (o.cfr) std::fprintf(stderr, ", \"cfr\": {\"papr_db\": %.2f, \"iterations\": %u}", o.cfr_papr_db, o.cfr_iterations);
        if (o.dpd) std::fprintf(stderr, ", \"dpd\": {\"order\": %u}", o.dpd_order);
        if (modulator && !ideal.empty()) {
            const Mode& m = modulator->transmission_mode();
            const std::vector<Sample> plain = filtered_whole(ideal);
            sent = filtered_whole(sent);
            if (o.dpd) predistorter.apply_in_place(sent);
            const auto stage = [&](const char* name, const std::vector<Sample>& signal, const char* after) {
                const Papr papr = measure_papr(signal, m, o.oversample);
                const Mask mask = measure_mask(signal, o.oversample);
                std::fprintf(stderr,
                             "\"%s\": {\"papr_db\": %.2f, \"papr_9999_db\": %.2f, \"mer_db\": %.2f, \"mask_checked_up_to_hz\": %.0f, "
                             "\"critical_area\": {\"margin_db\": %.2f, \"passed\": %s}, "
                             "\"other_cases\": {\"margin_db\": %.2f, \"passed\": %s}}%s",
                             name, papr.peak_db, papr.p9999_db, measure_mer(ideal, signal, m, o.oversample), mask.checked_up_to_hz,
                             mask.critical_area.margin_db, mask.critical_area.passed ? "true" : "false",
                             mask.other_cases.margin_db, mask.other_cases.passed ? "true" : "false", after);
            };
            std::fputs(", \"measurements\": {\"simulated\": true, ", stderr);
            stage("before", plain, ", ");
            stage("after", sent, ", ");
            stage("amplifier_before", amplifier.apply(plain), ", ");
            stage("amplifier_after", amplifier.apply(sent), "}");
        }
        std::fputs("}\n", stderr);
    }
    return failed ? 1 : 0;
}

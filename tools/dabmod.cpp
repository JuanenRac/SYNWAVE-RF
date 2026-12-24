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
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#include "synwave/dabmod/fir.hpp"
#include "synwave/dabmod/modulator.hpp"
#include "synwave/dabmod/output.hpp"
#include "synwave/dabmod/settings.hpp"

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
        if (arg == "--fir" || arg == "--report") {
            set_option(o, arg.substr(2), "on");
            continue;
        }
        if (arg == "--no-fir" || arg == "--no-report" || arg == "--no-pairs" || arg == "--no-iq-hex") {
            set_option(o, arg == "--no-iq-hex" ? "iq_hex" : arg.substr(5), "off");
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
        const std::string why = set_option(o, arg.substr(2), value);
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

    const auto write = [&](const std::vector<Sample>& block) {
        bytes.clear();
        clipped += encode_samples(block, *o.format, bytes);
        written += block.size();
        if (!bytes.empty() && std::fwrite(bytes.data(), 1, bytes.size(), out.get()) != bytes.size()) failed = true;
    };

    while (!failed) {
        const std::size_t got = std::fread(raw.data(), 1, raw.size(), in.get());
        if (got == 0) break;
        if (got != raw.size()) {
            error = "the input ends inside a frame";
            failed = true;
            break;
        }
        EtiFrame frame;
        if (!read_eti_frame(raw.data(), frame, error)) {
            failed = true;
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
                filter = std::make_unique<FirFilter>(lowpass_taps(taps, o.cutoff, rate, o.beta));
            }
            modulator = std::make_unique<Modulator>(Settings{number_of_mode, o.oversample, o.level});
        }
        const PushResult result = modulator->push(frame, samples);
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
        if (filter) {
            filter->process(samples, filtered);
            write(filtered);
        } else {
            write(samples);
        }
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
    if (o.report) std::fprintf(stderr,
                 "{\"mode\": %u, \"sample_rate_hz\": %.0f, \"eti_frames\": %llu, \"eti_frames_with_error_flag\": %llu, "
                 "\"transmission_frames\": %llu, \"samples\": %llu, \"clipped\": %llu}\n",
                 modulator ? modulator->transmission_mode().number : 0U, rate, static_cast<unsigned long long>(eti_frames),
                 static_cast<unsigned long long>(errored), static_cast<unsigned long long>(transmission_frames),
                 static_cast<unsigned long long>(written), static_cast<unsigned long long>(clipped));
    return failed ? 1 : 0;
}

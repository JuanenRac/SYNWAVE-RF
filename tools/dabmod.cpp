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
    "  --no-fir                     no filter\n"
    "  --pairs FILE                 test vectors: the bits of each QPSK symbol, one hex digit per line\n"
    "  --iq-hex FILE                test vectors: each sample as 8 hex digits, 16 bits of I then of Q (no filter)\n"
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

bool number(const char* text, double low, double high, double& out) {
    char* end = nullptr;
    const double value = std::strtod(text, &end);
    if (end == text || *end != '\0' || !std::isfinite(value) || value < low || value > high) return false;
    out = value;
    return true;
}

int usage(const std::string& why) {
    std::fprintf(stderr, "synwave-dabmod: %s\n%s", why.c_str(), kUsage);
    return 2;
}

struct Options {
    std::string input, output, pairs, iq_hex;
    std::optional<Format> format;
    unsigned mode = 0, oversample = 1;
    double level = 0.2, cutoff = 850000.0, beta = 5.65;
    std::size_t taps = 0;
    bool filter = true;
};

}  // namespace

int main(int argc, char** argv) {
    Options o;
    std::vector<std::string> names;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            std::fputs(kUsage, stdout);
            return 0;
        }
        if (arg == "--no-fir") {
            o.filter = false;
            continue;
        }
        if (arg.size() < 2 || arg.compare(0, 2, "--") != 0) {
            names.push_back(arg);
            continue;
        }
        if (i + 1 >= argc) return usage(arg + " needs a value");
        const char* value = argv[++i];
        double x = 0.0;
        if (arg == "--format") {
            Format f = Format::kCf32;
            if (!parse_format(value, f)) return usage("unknown format");
            o.format = f;
        } else if (arg == "--mode") {
            if (!number(value, 1, 4, x) || x != std::floor(x)) return usage("the mode is 1, 2, 3 or 4");
            o.mode = static_cast<unsigned>(x);
        } else if (arg == "--rate") {
            if (!number(value, 1, 1e9, x) || (x != 2048000 && x != 4096000 && x != 8192000)) return usage("the rate is 2048000, 4096000 or 8192000");
            o.oversample = static_cast<unsigned>(x / kElementaryRateHz);
        } else if (arg == "--level") {
            if (!number(value, 0.001, 1.0, o.level)) return usage("the level goes from 0.001 to 1");
        } else if (arg == "--cutoff") {
            if (!number(value, 1000.0, 4096000.0, o.cutoff)) return usage("the cutoff goes from 1000 to 4096000 Hz");
        } else if (arg == "--taps") {
            if (!number(value, 3, 1001, x) || x != std::floor(x) || static_cast<int>(x) % 2 == 0) return usage("the taps are an odd number from 3 to 1001");
            o.taps = static_cast<std::size_t>(x);
        } else if (arg == "--beta") {
            if (!number(value, 0.0, 20.0, o.beta)) return usage("beta goes from 0 to 20");
        } else if (arg == "--pairs") {
            o.pairs = value;
        } else if (arg == "--iq-hex") {
            o.iq_hex = value;
        } else {
            return usage("unknown option " + arg);
        }
    }
    if (names.size() != 2) return usage("an input and an output are needed");
    o.input = names[0];
    o.output = names[1];
    if (!o.format) {
        const std::size_t dot = o.output.find_last_of('.');
        Format f = Format::kCf32;
        if (dot == std::string::npos || !parse_format(o.output.substr(dot + 1), f)) return usage("say the format of the output with --format");
        o.format = f;
    }
    const double rate = static_cast<double>(kElementaryRateHz) * o.oversample;
    if (o.filter && o.cutoff >= rate / 2.0) return usage("the cutoff has to be under half the sample rate");

    const File in = open_file(o.input, false);
    if (!in) {
        std::fprintf(stderr, "synwave-dabmod: cannot read %s\n", o.input.c_str());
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
            if (o.filter) {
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
            out = open_file(o.output, true);
            if (!o.pairs.empty()) pairs = open_file(o.pairs, true);
            if (!o.iq_hex.empty()) iq_hex = open_file(o.iq_hex, true);
            if (!out || (!o.pairs.empty() && !pairs) || (!o.iq_hex.empty() && !iq_hex)) {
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
    std::fprintf(stderr,
                 "{\"mode\": %u, \"sample_rate_hz\": %.0f, \"eti_frames\": %llu, \"eti_frames_with_error_flag\": %llu, "
                 "\"transmission_frames\": %llu, \"samples\": %llu, \"clipped\": %llu}\n",
                 modulator ? modulator->transmission_mode().number : 0U, rate, static_cast<unsigned long long>(eti_frames),
                 static_cast<unsigned long long>(errored), static_cast<unsigned long long>(transmission_frames),
                 static_cast<unsigned long long>(written), static_cast<unsigned long long>(clipped));
    return failed ? 1 : 0;
}

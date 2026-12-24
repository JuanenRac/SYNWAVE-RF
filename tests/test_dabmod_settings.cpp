// =============================================================================
// SYNWAVE - tests/test_dabmod_settings.cpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
// The settings of synwave-dabmod: the defaults, every switch, the example file and what is refused.
#include <fstream>
#include <sstream>

#include "dabmod_support.hpp"
#include "synwave/dabmod/settings.hpp"

namespace {

using namespace synwave::rf::dabmod;

int defaults_and_example() {
    const Options plain;
    CHECK(plain.fir && plain.report && !plain.pairs && !plain.iq_hex && plain.mode == 0 && plain.oversample == 1);
    std::ifstream in(std::string(SYNWAVE_SOURCE_DIR) + "/docs/examples/dabmod.conf");
    std::stringstream text;
    text << in.rdbuf();
    CHECK(!text.str().empty());
    Options o;
    CHECK(read_settings(o, text.str()).empty());
    // The example states the defaults.
    CHECK(o.fir && o.report && !o.pairs && !o.iq_hex && o.mode == 0 && o.oversample == 1 && o.taps == 0 && !o.format);
    CHECK(o.level == plain.level && o.cutoff == plain.cutoff && o.beta == plain.beta);
    return 0;
}

int switches() {
    Options o;
    CHECK(read_settings(o, "fir = off\r\n# a comment\n\n  pairs=on\npairs_file = a.hex\niq_hex = on\niq_hex_file = b.hex\nreport = off\n").empty());
    CHECK(!o.fir && o.pairs && o.iq_hex && !o.report && o.pairs_file == "a.hex" && o.iq_hex_file == "b.hex");
    CHECK(set_option(o, "fir", "on").empty() && set_option(o, "pairs", "off").empty() && set_option(o, "iq_hex", "off").empty());
    CHECK(o.fir && !o.pairs && !o.iq_hex);
    CHECK(set_option(o, "mode", "3").empty() && o.mode == 3 && set_option(o, "mode", "eti").empty() && o.mode == 0);
    CHECK(set_option(o, "rate", "8192000").empty() && o.oversample == 4);
    CHECK(set_option(o, "format", "cu8").empty() && o.format == Format::kCu8);
    return 0;
}

int refusals() {
    const Options before;
    Options o;
    const char* bad[][2] = {{"fir", "yes"}, {"pairs", "1"}, {"iq_hex", ""}, {"report", "no"}, {"mode", "5"}, {"mode", "1.5"},
                            {"rate", "1000000"}, {"level", "0"}, {"level", "nan"}, {"cutoff", "10x"}, {"taps", "64"}, {"beta", "-1"},
                            {"format", "wav"}, {"colour", "red"}};
    for (const auto& pair : bad) CHECK(!set_option(o, pair[0], pair[1]).empty());
    CHECK(o.fir == before.fir && o.level == before.level && o.mode == before.mode && o.taps == before.taps);
    CHECK(read_settings(o, "level = 0.3\nnonsense\n") == "line 2: a line is key = value");
    CHECK(read_settings(o, "fir = maybe\n") == "line 1: fir is on or off");
    return 0;
}

}  // namespace

int main() {
    CHECK(defaults_and_example() == 0);
    CHECK(switches() == 0);
    CHECK(refusals() == 0);
    std::printf("PASS\n");
    return 0;
}

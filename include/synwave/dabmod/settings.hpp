// =============================================================================
// SYNWAVE - include/synwave/dabmod/settings.hpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
// The settings of synwave-dabmod, from a file of `key = value` lines and from the command line. Every optional function has a
// switch of its own; the file keeps them from one run to the next.
#pragma once

#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "synwave/dabmod/output.hpp"
#include "synwave/dabmod/tables.hpp"
#include "synwave/dabmod/tii.hpp"

namespace synwave::rf::dabmod {

struct Options {
    std::optional<Format> format;  // else from the name of the output
    unsigned mode = 0;             // 0: the mode the ETI names
    unsigned oversample = 1;
    double level = 0.2;
    bool fir = true;
    double cutoff = 850000.0, beta = 5.65;
    std::size_t taps = 0;  // 0: 63 times the oversampling
    bool pairs = false, iq_hex = false;  // the two test vector files
    std::string pairs_file, iq_hex_file;
    bool report = true;  // the JSON report on stderr
    // Single frequency network: place the frames by their time stamps. Without a stamp the frame is silence.
    bool sfn = false, sfn_mute = true;
    double sfn_offset_us = 0.0;
    bool tii = false;  // transmitter identification
    unsigned tii_main = 0, tii_sub = 0;
    double tii_level_db = 0.0, tii_delay_us = 0.0;
    std::vector<TiiTransmitter> tii_more;
    unsigned window = 0;  // samples at 2.048 MS/s
    bool loop = false;    // time interleaving around the whole input
    bool cfr = false;  // crest factor reduction
    double cfr_papr_db = 8.0;
    unsigned cfr_iterations = 4;
    bool dpd = false;  // predistortion against the SIMULATED amplifier
    unsigned dpd_order = 9;
    double pa_backoff_db = 9.0, pa_smoothness = 2.0, pa_phase_deg = 10.0;  // the SIMULATED amplifier
    bool measure = false;  // PAPR, MER and mask in the report
    unsigned measure_frames = 2;
};

inline bool parse_number(const std::string& text, double low, double high, double& out) {
    char* end = nullptr;
    const double value = std::strtod(text.c_str(), &end);
    if (text.empty() || end != text.c_str() + text.size() || !std::isfinite(value) || value < low || value > high) return false;
    out = value;
    return true;
}

inline bool parse_switch(const std::string& text, bool& out) {
    if (text == "on") out = true;
    else if (text == "off") out = false;
    else return false;
    return true;
}

// A whole number from `low` to `high`; a refused text changes nothing.
inline bool parse_whole(const std::string& text, unsigned low, unsigned high, unsigned& out) {
    double x = 0.0;
    if (!parse_number(text, low, high, x) || x != std::floor(x)) return false;
    out = static_cast<unsigned>(x);
    return true;
}

// "MAIN:SUB[:LEVEL_DB[:DELAY_US]]" into `out`; false for anything else.
inline bool parse_tii(const std::string& text, TiiTransmitter& out) {
    std::vector<std::string> parts;
    for (std::size_t from = 0;;) {
        const std::size_t colon = text.find(':', from);
        parts.push_back(text.substr(from, colon == std::string::npos ? colon : colon - from));
        if (colon == std::string::npos) break;
        from = colon + 1;
    }
    if (parts.size() < 2 || parts.size() > 4) return false;
    TiiTransmitter t;
    if (!parse_whole(parts[0], 0, 69, t.main) || !parse_whole(parts[1], 0, 23, t.sub)) return false;
    if (parts.size() > 2 && !parse_number(parts[2], -60.0, 20.0, t.level_db)) return false;
    if (parts.size() > 3 && !parse_number(parts[3], -1000.0, 1000.0, t.delay_us)) return false;
    out = t;
    return true;
}

// Sets one key. Returns an empty text, or why the value was refused; a refused value changes nothing.
inline std::string set_option(Options& o, const std::string& key, const std::string& value) {
    double x = 0.0;
    if (key == "format") {
        Format f = Format::kCf32;
        if (!parse_format(value, f)) return "unknown format";
        o.format = f;
    } else if (key == "mode") {
        if (value == "eti") o.mode = 0;
        else if (parse_number(value, 1, 4, x) && x == std::floor(x)) o.mode = static_cast<unsigned>(x);
        else return "the mode is eti, 1, 2, 3 or 4";
    } else if (key == "rate") {
        if (!parse_number(value, 1, 1e9, x) || (x != 2048000 && x != 4096000 && x != 8192000)) return "the rate is 2048000, 4096000 or 8192000";
        o.oversample = static_cast<unsigned>(x / kElementaryRateHz);
    } else if (key == "level") {
        if (!parse_number(value, 0.001, 1.0, o.level)) return "the level goes from 0.001 to 1";
    } else if (key == "fir") {
        if (!parse_switch(value, o.fir)) return "fir is on or off";
    } else if (key == "cutoff") {
        if (!parse_number(value, 1000.0, 4096000.0, o.cutoff)) return "the cutoff goes from 1000 to 4096000 Hz";
    } else if (key == "taps") {
        if (!parse_number(value, 3, 1001, x) || x != std::floor(x) || static_cast<int>(x) % 2 == 0) return "the taps are an odd number from 3 to 1001";
        o.taps = static_cast<std::size_t>(x);
    } else if (key == "beta") {
        if (!parse_number(value, 0.0, 20.0, o.beta)) return "beta goes from 0 to 20";
    } else if (key == "pairs") {
        if (!parse_switch(value, o.pairs)) return "pairs is on or off";
    } else if (key == "pairs_file") {
        o.pairs_file = value;
    } else if (key == "iq_hex") {
        if (!parse_switch(value, o.iq_hex)) return "iq_hex is on or off";
    } else if (key == "iq_hex_file") {
        o.iq_hex_file = value;
    } else if (key == "report") {
        if (!parse_switch(value, o.report)) return "report is on or off";
    } else if (key == "sfn") {
        if (!parse_switch(value, o.sfn)) return "sfn is on or off";
    } else if (key == "sfn_mute") {
        if (!parse_switch(value, o.sfn_mute)) return "sfn_mute is on or off";
    } else if (key == "sfn_offset_us") {
        if (!parse_number(value, -1e6, 1e6, o.sfn_offset_us)) return "the offset goes from -1000000 to 1000000 microseconds";
    } else if (key == "tii") {
        if (!parse_switch(value, o.tii)) return "tii is on or off";
    } else if (key == "tii_main") {
        if (!parse_whole(value, 0, 69, o.tii_main)) return "the TII main identifier goes from 0 to 69";
    } else if (key == "tii_sub") {
        if (!parse_whole(value, 0, 23, o.tii_sub)) return "the TII sub identifier goes from 0 to 23";
    } else if (key == "tii_level_db") {
        if (!parse_number(value, -60.0, 20.0, o.tii_level_db)) return "the TII level goes from -60 to 20 dB";
    } else if (key == "tii_delay_us") {
        if (!parse_number(value, -1000.0, 1000.0, o.tii_delay_us)) return "the TII delay goes from -1000 to 1000 microseconds";
    } else if (key == "tii_also") {
        std::vector<TiiTransmitter> more;
        for (std::size_t from = 0; from < value.size();) {
            std::size_t comma = value.find(',', from);
            if (comma == std::string::npos) comma = value.size();
            TiiTransmitter t;
            if (!parse_tii(value.substr(from, comma - from), t) || more.size() >= 32) {
                return "tii_also is a list of MAIN:SUB[:LEVEL_DB[:DELAY_US]], at most 32";
            }
            more.push_back(t);
            from = comma + 1;
        }
        o.tii_more = std::move(more);
    } else if (key == "window") {
        if (!parse_whole(value, 0, 252, o.window)) return "the window goes from 0 to half the guard interval, at most 252 samples";
    } else if (key == "loop") {
        if (!parse_switch(value, o.loop)) return "loop is on or off";
    } else if (key == "cfr") {
        if (!parse_switch(value, o.cfr)) return "cfr is on or off";
    } else if (key == "cfr_papr_db") {
        if (!parse_number(value, 3.0, 15.0, o.cfr_papr_db)) return "the clipping level goes from 3 to 15 dB";
    } else if (key == "cfr_iterations") {
        if (!parse_whole(value, 1, 16, o.cfr_iterations)) return "the clipping iterations go from 1 to 16";
    } else if (key == "dpd") {
        if (!parse_switch(value, o.dpd)) return "dpd is on or off";
    } else if (key == "dpd_order") {
        unsigned order = 0;
        if (!parse_whole(value, 3, 11, order) || order % 2 == 0) return "the order of the predistorter is 3, 5, 7, 9 or 11";
        o.dpd_order = order;
    } else if (key == "pa_backoff_db") {
        if (!parse_number(value, 3.0, 20.0, o.pa_backoff_db)) return "the back off goes from 3 to 20 dB";
    } else if (key == "pa_smoothness") {
        if (!parse_number(value, 0.5, 10.0, o.pa_smoothness)) return "the smoothness goes from 0.5 to 10";
    } else if (key == "pa_phase_deg") {
        if (!parse_number(value, 0.0, 45.0, o.pa_phase_deg)) return "the phase shift goes from 0 to 45 degrees";
    } else if (key == "measure") {
        if (!parse_switch(value, o.measure)) return "measure is on or off";
    } else if (key == "measure_frames") {
        if (!parse_whole(value, 1, 8, o.measure_frames)) return "the measured frames go from 1 to 8";
    } else {
        return "unknown setting " + key;
    }
    return {};
}

// Reads the text of a settings file: `key = value` lines; empty lines and lines that start with # are left out. Returns an
// empty text, or the line and the reason of the first refusal.
inline std::string read_settings(Options& o, const std::string& text) {
    const auto trim = [](const std::string& s) {
        const std::size_t first = s.find_first_not_of(" \t\r");
        return first == std::string::npos ? std::string() : s.substr(first, s.find_last_not_of(" \t\r") - first + 1);
    };
    std::istringstream lines(text);
    std::string line;
    for (std::size_t number = 1; std::getline(lines, line); ++number) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        const std::size_t equals = line.find('=');
        const std::string why = equals == std::string::npos
                                    ? std::string("a line is key = value")
                                    : set_option(o, trim(line.substr(0, equals)), trim(line.substr(equals + 1)));
        if (!why.empty()) return "line " + std::to_string(number) + ": " + why;
    }
    return {};
}

}  // namespace synwave::rf::dabmod

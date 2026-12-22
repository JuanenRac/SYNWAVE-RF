// =============================================================================
// SYNWAVE - include/synwave/level_chain.hpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
// Model of the level and gain along an RF chain, with the uncertainty of every stage.
//
// A host model, not a design: the stages and their numbers come from a configuration text (see tests/chain_model.cfg) and none of them is an approved
// value. The model carries three figures per point: the nominal level, the worst-case window (every tolerance at its limit, in the same direction) and a
// statistical spread (each tolerance read as a flat distribution between its limits and added in quadrature). A stage that would run past its saturation
// level is held there; one whose worst-case input goes past its maximum input is flagged. It reads and commands nothing.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <string>
#include <vector>

namespace synwave::rf {

struct Stage {
    std::string name;
    double gain_db = 0.0;      // nominal gain; negative for a loss
    double tol_db = 0.0;       // gain tolerance, plus or minus
    double max_in_dbm = 0.0;   // highest input the stage is meant to take
    double sat_out_dbm = 0.0;  // output level the stage cannot exceed
};

struct ChainModel {
    double input_dbm = 0.0;
    double input_tol_db = 0.0;  // uncertainty of the level at the input, plus or minus
    std::vector<Stage> stages;
};

struct ParseResult {
    bool ok = false;
    std::string error;
    ChainModel model;
};

namespace detail {

inline std::string trim(const std::string& text) {
    const char* blanks = " \t\r\n";
    const std::size_t first = text.find_first_not_of(blanks);
    if (first == std::string::npos) return std::string();
    const std::size_t last = text.find_last_not_of(blanks);
    return text.substr(first, last - first + 1);
}

inline bool parse_number(const std::string& text, double& out) {
    if (text.empty()) return false;
    char* end = nullptr;
    const double value = std::strtod(text.c_str(), &end);
    if (end != text.c_str() + text.size() || !std::isfinite(value)) return false;
    out = value;
    return true;
}

inline bool parse_index(const std::string& text, std::size_t& out) {
    if (text.empty() || text.size() > 2 || text.find_first_not_of("0123456789") != std::string::npos) return false;
    out = static_cast<std::size_t>(std::atoi(text.c_str()));
    return true;
}

inline ParseResult fail(const std::string& message, std::size_t line) {
    ParseResult result;
    result.error = "line " + std::to_string(line) + ": " + message;
    return result;
}

}  // namespace detail

// Text of key=value lines; blank lines and lines starting with # are ignored. Keys: input_dbm, input_tol_db and, for every stage from 0 up without gaps,
// stage.N.name, stage.N.gain_db, stage.N.tol_db, stage.N.max_in_dbm, stage.N.sat_out_dbm. Anything else, a repeated key or a bad number is refused.
inline ParseResult parse_chain_model(const std::string& text) {
    ParseResult result;
    ChainModel model;
    std::vector<unsigned> seen;  // one bit per stage field
    bool have_input = false;
    bool have_input_tol = false;
    std::size_t line_number = 0;
    std::size_t position = 0;
    while (position <= text.size()) {
        std::size_t newline = text.find('\n', position);
        if (newline == std::string::npos) newline = text.size();
        const std::string line = detail::trim(text.substr(position, newline - position));
        position = newline + 1;
        ++line_number;
        if (line.empty() || line[0] == '#') continue;
        const std::size_t equals = line.find('=');
        if (equals == std::string::npos) return detail::fail("expected key=value", line_number);
        const std::string key = detail::trim(line.substr(0, equals));
        const std::string value = detail::trim(line.substr(equals + 1));
        double number = 0.0;
        if (key == "input_dbm" || key == "input_tol_db") {
            bool& have = key == "input_dbm" ? have_input : have_input_tol;
            if (have) return detail::fail("repeated key " + key, line_number);
            if (!detail::parse_number(value, number)) return detail::fail("not a number: " + value, line_number);
            have = true;
            (key == "input_dbm" ? model.input_dbm : model.input_tol_db) = number;
            continue;
        }
        if (key.rfind("stage.", 0) != 0) return detail::fail("unknown key " + key, line_number);
        const std::size_t dot = key.find('.', 6);
        std::size_t index = 0;
        if (dot == std::string::npos || !detail::parse_index(key.substr(6, dot - 6), index)) return detail::fail("bad stage key " + key, line_number);
        const std::string field = key.substr(dot + 1);
        if (index >= model.stages.size()) {
            model.stages.resize(index + 1);
            seen.resize(index + 1, 0u);
        }
        Stage& stage = model.stages[index];
        unsigned bit = 0;
        if (field == "name") {
            bit = 1u;
            if (value.empty()) return detail::fail("empty name", line_number);
        } else if (field == "gain_db") {
            bit = 2u;
        } else if (field == "tol_db") {
            bit = 4u;
        } else if (field == "max_in_dbm") {
            bit = 8u;
        } else if (field == "sat_out_dbm") {
            bit = 16u;
        } else {
            return detail::fail("unknown stage field " + field, line_number);
        }
        if ((seen[index] & bit) != 0u) return detail::fail("repeated key " + key, line_number);
        seen[index] |= bit;
        if (bit == 1u) {
            stage.name = value;
            continue;
        }
        if (!detail::parse_number(value, number)) return detail::fail("not a number: " + value, line_number);
        if (bit == 2u) stage.gain_db = number;
        if (bit == 4u) stage.tol_db = number;
        if (bit == 8u) stage.max_in_dbm = number;
        if (bit == 16u) stage.sat_out_dbm = number;
    }
    if (!have_input || !have_input_tol) {
        result.error = "input_dbm and input_tol_db are required";
        return result;
    }
    if (model.input_tol_db < 0.0) {
        result.error = "input_tol_db cannot be negative";
        return result;
    }
    if (model.stages.empty()) {
        result.error = "the chain has no stage";
        return result;
    }
    for (std::size_t i = 0; i < model.stages.size(); ++i) {
        if (seen[i] != 31u) {
            result.error = "stage " + std::to_string(i) + " is missing or incomplete";
            return result;
        }
        if (model.stages[i].tol_db < 0.0) {
            result.error = "stage " + std::to_string(i) + " has a negative tolerance";
            return result;
        }
    }
    result.ok = true;
    result.model = model;
    return result;
}

struct StageReport {
    double in_nominal_dbm = 0.0;
    double in_high_dbm = 0.0;   // worst-case highest input
    double out_nominal_dbm = 0.0;
    double out_low_dbm = 0.0;   // worst-case lowest output
    double out_high_dbm = 0.0;  // worst-case highest output
    double sigma_db = 0.0;      // statistical spread of the output level
    double margin_db = 0.0;     // maximum input minus worst-case highest input; negative = can be overdriven
    bool overdrive_possible = false;
    bool saturated_nominal = false;
};

inline std::vector<StageReport> analyze(const ChainModel& model) {
    std::vector<StageReport> reports;
    const double third = 1.0 / 3.0;
    double nominal = model.input_dbm;
    double low = model.input_dbm - model.input_tol_db;
    double high = model.input_dbm + model.input_tol_db;
    double variance = model.input_tol_db * model.input_tol_db * third;
    for (const Stage& stage : model.stages) {
        StageReport report;
        report.in_nominal_dbm = nominal;
        report.in_high_dbm = high;
        report.margin_db = stage.max_in_dbm - high;
        report.overdrive_possible = high > stage.max_in_dbm;
        report.saturated_nominal = nominal + stage.gain_db > stage.sat_out_dbm;
        nominal = std::min(nominal + stage.gain_db, stage.sat_out_dbm);
        low = std::min(low + stage.gain_db - stage.tol_db, stage.sat_out_dbm);
        high = std::min(high + stage.gain_db + stage.tol_db, stage.sat_out_dbm);
        variance = report.saturated_nominal ? 0.0 : variance + stage.tol_db * stage.tol_db * third;
        report.out_nominal_dbm = nominal;
        report.out_low_dbm = low;
        report.out_high_dbm = high;
        report.sigma_db = std::sqrt(variance);
        reports.push_back(report);
    }
    return reports;
}

inline bool any_overdrive(const std::vector<StageReport>& reports) {
    return std::any_of(reports.begin(), reports.end(), [](const StageReport& r) { return r.overdrive_possible; });
}

// True when the whole worst-case window of the last stage lies within target plus or minus tolerance. An empty chain meets nothing.
inline bool meets_output_window(const std::vector<StageReport>& reports, double target_dbm, double tolerance_db) {
    if (reports.empty()) return false;
    const StageReport& last = reports.back();
    return last.out_low_dbm >= target_dbm - tolerance_db && last.out_high_dbm <= target_dbm + tolerance_db;
}

}  // namespace synwave::rf

// =============================================================================
// SYNWAVE - tests/test_level_chain_limits.cpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
// Limits and failures of the level chain model: values exactly on a limit, saturation, the size of the chain and the text of every refusal.
#include "synwave/level_chain.hpp"

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <string>
#include <vector>

#define CHECK(condition) do { if (!(condition)) { std::printf("FAIL line %d\n", __LINE__); return 1; } } while (false)

namespace {

bool near(double a, double b) { return std::fabs(a - b) < 1e-9; }

using synwave::rf::parse_chain_model;

const std::string kHead = "input_dbm=0\ninput_tol_db=0.5\n";

std::string stage_text(std::size_t index, const std::string& name, const std::string& gain, const std::string& tol, const std::string& max_in,
                       const std::string& sat_out) {
    const std::string prefix = "stage." + std::to_string(index) + ".";
    return prefix + "name=" + name + "\n" + prefix + "gain_db=" + gain + "\n" + prefix + "tol_db=" + tol + "\n" + prefix + "max_in_dbm=" + max_in + "\n" +
           prefix + "sat_out_dbm=" + sat_out + "\n";
}

std::string error_of(const std::string& text) {
    const synwave::rf::ParseResult result = parse_chain_model(text);
    return result.ok ? std::string("accepted") : result.error;
}

}  // namespace

int main() {
    using namespace synwave::rf;

    // The text of every refusal says where and why.
    CHECK(error_of("") == "input_dbm and input_tol_db are required");
    CHECK(error_of("input_dbm=0\n") == "input_dbm and input_tol_db are required");
    CHECK(error_of(kHead) == "the chain has no stage");
    CHECK(error_of("input_dbm=0\ninput_tol_db=-1\n") == "input_tol_db cannot be negative");
    CHECK(error_of("input_dbm=0\ninput_tol_db=0\nstage.0.name=a\n") == "stage 0 is missing or incomplete");
    CHECK(error_of(kHead + stage_text(0, "a", "1", "0", "0", "10") + "stage.1.name=b\n") == "stage 1 is missing or incomplete");
    CHECK(error_of(kHead + stage_text(0, "a", "1", "-0.5", "0", "10")) == "stage 0 has a negative tolerance");
    CHECK(error_of("bar=1\n") == "line 1: unknown key bar");
    CHECK(error_of("# first\n\nno equals sign\n") == "line 3: expected key=value");
    CHECK(error_of("input_dbm=1\ninput_dbm=2\n") == "line 2: repeated key input_dbm");
    CHECK(error_of("input_dbm=0\ninput_tol_db=abc\n") == "line 2: not a number: abc");
    CHECK(error_of("stage.x.name=a\n") == "line 1: bad stage key stage.x.name");
    CHECK(error_of("stage.0.colour=red\n") == "line 1: unknown stage field colour");
    CHECK(error_of("stage.0.name=\n") == "line 1: empty name");
    CHECK(error_of(kHead + stage_text(0, "a", "1", "0", "0", "10") + "stage.0.gain_db=2\n") == "line 8: repeated key stage.0.gain_db");

    // Values that are not finite numbers or are not plain numbers.
    const char* const bad_numbers[] = {"nan", "NaN", "inf", "-inf", "infinity", "1e999", "-1e999", "", "1,5", "1.5x", "1 5", "--1", "dB"};
    for (const char* bad : bad_numbers) {
        CHECK(error_of(std::string("input_dbm=") + bad + "\ninput_tol_db=0\n" + stage_text(0, "a", "1", "0", "0", "10")) != "accepted");
        CHECK(error_of(kHead + stage_text(0, "a", bad, "0", "0", "10")) != "accepted");
        CHECK(error_of(kHead + stage_text(0, "a", "1", bad, "0", "10")) != "accepted");
        CHECK(error_of(kHead + stage_text(0, "a", "1", "0", bad, "10")) != "accepted");
        CHECK(error_of(kHead + stage_text(0, "a", "1", "0", "0", bad)) != "accepted");
    }

    // Keys that are not stage keys, or whose index is not allowed.
    const char* const bad_keys[] = {"stage.=1", "stage..name=a", "stage.0=1", "stage.0.=1", "stage.-1.name=a", "stage.+1.name=a", "stage.100.name=a",
                                    "stage.1x.name=a", "stage.0.name.x=a", "stagex.0.name=a", "=5", "Stage.0.name=a", "input_dbm2=1"};
    for (const char* bad : bad_keys) CHECK(error_of(kHead + stage_text(0, "a", "1", "0", "0", "10") + bad + "\n") != "accepted");
    CHECK(error_of(kHead + stage_text(0, "a", "1", "0", "0", "10") + "stage.99.name=z\n") == "stage 1 is missing or incomplete");

    // Text that is accepted although it looks odd.
    CHECK(error_of(kHead + stage_text(0, "a", "1", "0", "0", "10")) == "accepted");
    CHECK(error_of("input_dbm = 0 \r\n\tinput_tol_db\t=\t0.5\r\n" + stage_text(0, "a", " 1 ", "0", "0", "10")) == "accepted");  // blanks and CRLF
    CHECK(error_of(kHead + stage_text(0, "a", "+1", "0", "0", "1e1")) == "accepted");
    CHECK(error_of(kHead + stage_text(0, "a", "-0", "0", "0", "10")) == "accepted");
    {
        std::string no_final_newline = kHead + stage_text(0, "a", "1", "0", "0", "10");
        no_final_newline.pop_back();
        CHECK(no_final_newline.back() == '0' && error_of(no_final_newline) == "accepted");
    }
    CHECK(error_of("  # indented comment\n" + kHead + stage_text(0, "a", "1", "0", "0", "10")) == "accepted");
    CHECK(error_of(kHead + stage_text(0, "a", "1", "0", "0", "10") + "\n\n\n") == "accepted");
    {
        const ParseResult named = parse_chain_model(kHead + stage_text(0, "a=b # c", "1", "0", "0", "10"));
        CHECK(named.ok && named.model.stages[0].name == "a=b # c");  // the first = splits the line, the rest is the name
        const ParseResult padded = parse_chain_model(kHead + stage_text(0, "  two words  ", "1", "0", "0", "10"));
        CHECK(padded.ok && padded.model.stages[0].name == "two words");
    }

    // Stages in any order, and a leading zero in the index.
    {
        const ParseResult shuffled = parse_chain_model(kHead + stage_text(1, "second", "2", "0", "0", "10") + stage_text(0, "first", "1", "0", "0", "10"));
        CHECK(shuffled.ok && shuffled.model.stages.size() == 2);
        CHECK(shuffled.model.stages[0].name == "first" && shuffled.model.stages[1].name == "second");
        const ParseResult zero = parse_chain_model(kHead + "stage.00.name=a\nstage.00.gain_db=1\nstage.00.tol_db=0\nstage.00.max_in_dbm=0\nstage.00.sat_out_dbm=10\n");
        CHECK(zero.ok && zero.model.stages.size() == 1);
        CHECK(error_of(kHead + stage_text(0, "a", "1", "0", "0", "10") + "stage.00.name=b\n") == "line 8: repeated key stage.00.name");
    }

    // A refused text leaves nothing behind.
    {
        const ParseResult refused_result = parse_chain_model(kHead + stage_text(0, "a", "1", "0", "0", "10") + "volume=3\n");
        CHECK(!refused_result.ok && refused_result.model.stages.empty() && !refused_result.error.empty());
        const ParseResult accepted_result = parse_chain_model(kHead + stage_text(0, "a", "1", "0", "0", "10"));
        CHECK(accepted_result.ok && accepted_result.error.empty());
    }

    // The biggest chain the parser allows: 100 stages, each passing the level on unchanged.
    {
        std::string text = kHead;
        for (std::size_t i = 0; i < 100; ++i) text += stage_text(i, "s" + std::to_string(i), "0", "0.01", "10", "20");
        const ParseResult big = parse_chain_model(text);
        CHECK(big.ok && big.model.stages.size() == 100);
        const std::vector<StageReport> reports = analyze(big.model);
        CHECK(reports.size() == 100);
        CHECK(near(reports[99].out_nominal_dbm, 0.0));
        CHECK(near(reports[99].out_low_dbm, -0.5 - 100 * 0.01) && near(reports[99].out_high_dbm, 0.5 + 100 * 0.01));
        CHECK(near(reports[99].sigma_db, std::sqrt((0.25 + 100 * 0.0001) / 3.0)));
        CHECK(!any_overdrive(reports));
        CHECK(error_of(text + stage_text(100, "s100", "0", "0", "10", "20")) != "accepted");
    }

    // Overdrive and saturation sit exactly on their limits.
    {
        ChainModel model;
        model.input_dbm = 10.0;
        model.input_tol_db = 0.0;
        model.stages.push_back(Stage{"a", 0.0, 0.0, 10.0, 10.0});
        std::vector<StageReport> r = analyze(model);
        CHECK(!r[0].overdrive_possible && near(r[0].margin_db, 0.0));  // the input is exactly the maximum
        CHECK(!r[0].saturated_nominal && near(r[0].out_nominal_dbm, 10.0));  // the output is exactly the saturation level
        model.stages[0].gain_db = 0.5;
        r = analyze(model);
        CHECK(r[0].saturated_nominal && near(r[0].out_nominal_dbm, 10.0) && near(r[0].out_low_dbm, 10.0) && near(r[0].out_high_dbm, 10.0));
        model.stages[0].max_in_dbm = 9.5;
        r = analyze(model);
        CHECK(r[0].overdrive_possible && near(r[0].margin_db, -0.5));
    }

    // A loss stage cannot lift a level that is already past its saturation, and holding it there removes the spread that came before.
    {
        ChainModel model;
        model.input_dbm = 50.0;
        model.input_tol_db = 2.0;
        model.stages.push_back(Stage{"loss", -1.0, 0.5, 60.0, 40.0});
        model.stages.push_back(Stage{"next", 0.0, 3.0, 60.0, 100.0});
        const std::vector<StageReport> r = analyze(model);
        CHECK(r[0].saturated_nominal);
        CHECK(near(r[0].out_nominal_dbm, 40.0) && near(r[0].out_low_dbm, 40.0) && near(r[0].out_high_dbm, 40.0) && near(r[0].sigma_db, 0.0));
        CHECK(!r[1].saturated_nominal);
        CHECK(near(r[1].in_nominal_dbm, 40.0) && near(r[1].in_high_dbm, 40.0));
        CHECK(near(r[1].out_low_dbm, 37.0) && near(r[1].out_high_dbm, 43.0));
        CHECK(near(r[1].sigma_db, std::sqrt(3.0)));  // only its own tolerance: 9 / 3
    }

    // A worst-case low level can be held at saturation when even that is above it.
    {
        ChainModel model;
        model.input_dbm = 30.0;
        model.input_tol_db = 0.0;
        model.stages.push_back(Stage{"a", 20.0, 1.0, 100.0, 40.0});
        const std::vector<StageReport> r = analyze(model);
        CHECK(near(r[0].out_low_dbm, 40.0) && near(r[0].out_high_dbm, 40.0) && r[0].saturated_nominal);
    }

    // A single stage with a loss and the tolerance of the input only.
    {
        ChainModel model;
        model.input_dbm = -20.0;
        model.input_tol_db = 1.0;
        model.stages.push_back(Stage{"pad", -6.0, 0.0, 0.0, 0.0});
        const std::vector<StageReport> r = analyze(model);
        CHECK(near(r[0].out_nominal_dbm, -26.0) && near(r[0].out_low_dbm, -27.0) && near(r[0].out_high_dbm, -25.0));
        CHECK(near(r[0].sigma_db, std::sqrt(1.0 / 3.0)));
        CHECK(near(r[0].margin_db, 0.0 - (-19.0)));
        CHECK(!r[0].overdrive_possible && !r[0].saturated_nominal);
    }

    // The output window includes its edges and an empty chain meets nothing, whatever the target.
    {
        ChainModel model;
        model.input_dbm = 10.0;
        model.input_tol_db = 0.5;
        model.stages.push_back(Stage{"a", 0.0, 0.25, 100.0, 100.0});
        const std::vector<StageReport> r = analyze(model);  // output window 9.25 to 10.75, all exact in binary
        CHECK(meets_output_window(r, 10.0, 0.75));
        CHECK(!meets_output_window(r, 10.0, 0.5));
        CHECK(meets_output_window(r, 10.5, 1.25) && !meets_output_window(r, 10.5, 1.0));  // too low
        CHECK(meets_output_window(r, 9.5, 1.25) && !meets_output_window(r, 9.5, 1.0));    // too high
        CHECK(!meets_output_window(r, 10.0, -1.0));                                       // a negative tolerance meets nothing
        CHECK(!meets_output_window(std::vector<StageReport>(), 0.0, 0.0));
        CHECK(!any_overdrive(std::vector<StageReport>()));
        CHECK(analyze(ChainModel{}).empty());
    }

    return 0;
}

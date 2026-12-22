// =============================================================================
// SYNWAVE - tests/test_level_chain.cpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
#include "synwave/level_chain.hpp"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

#define CHECK(condition) do { if (!(condition)) { std::printf("FAIL line %d\n", __LINE__); return 1; } } while (false)

namespace {

bool near(double a, double b) { return std::fabs(a - b) < 1e-9; }

std::string read_file(const std::string& path) {
    std::ifstream in(path);
    std::stringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

bool refused(const std::string& text) { return !synwave::rf::parse_chain_model(text).ok; }

}  // namespace

int main() {
    using namespace synwave::rf;

    const ParseResult shipped = parse_chain_model(read_file(std::string(SYNWAVE_TEST_DIR) + "/chain_model.cfg"));
    CHECK(shipped.ok);
    CHECK(shipped.model.stages.size() == 3);
    CHECK(shipped.model.stages[1].name == "amplifier");
    CHECK(near(shipped.model.stages[2].gain_db, -1.0));
    CHECK(near(shipped.model.input_tol_db, 0.5));

    // Nominal case worked out by hand: 0 dBm in, +20, +17, -1 dB.
    const std::vector<StageReport> r = analyze(shipped.model);
    CHECK(r.size() == 3);
    CHECK(near(r[0].out_nominal_dbm, 20.0) && near(r[0].out_low_dbm, 18.5) && near(r[0].out_high_dbm, 21.5));
    CHECK(near(r[0].margin_db, 9.5));
    CHECK(near(r[0].sigma_db, std::sqrt(1.25 / 3.0)));
    CHECK(near(r[1].in_nominal_dbm, 20.0) && near(r[1].in_high_dbm, 21.5) && near(r[1].margin_db, 3.5));
    CHECK(near(r[1].out_nominal_dbm, 37.0) && near(r[1].out_low_dbm, 34.0) && near(r[1].out_high_dbm, 40.0));
    CHECK(near(r[1].sigma_db, std::sqrt(3.5 / 3.0)));
    CHECK(near(r[2].margin_db, 5.0));
    CHECK(near(r[2].out_nominal_dbm, 36.0) && near(r[2].out_low_dbm, 32.7) && near(r[2].out_high_dbm, 39.3));
    CHECK(near(r[2].sigma_db, std::sqrt(3.59 / 3.0)));
    CHECK(!any_overdrive(r));
    CHECK(!r[0].saturated_nominal && !r[1].saturated_nominal && !r[2].saturated_nominal);

    // The worst-case window of the last stage against a target.
    CHECK(meets_output_window(r, 36.0, 4.0));
    CHECK(!meets_output_window(r, 36.0, 3.0));
    CHECK(!meets_output_window(std::vector<StageReport>(), 36.0, 100.0));

    // The same chain driven 10 dB harder: both stages can be overdriven and the amplifier holds at its saturation level.
    ChainModel hot = shipped.model;
    hot.input_dbm = 10.0;
    const std::vector<StageReport> h = analyze(hot);
    CHECK(any_overdrive(h));
    CHECK(h[0].overdrive_possible && near(h[0].margin_db, -0.5));
    CHECK(h[1].overdrive_possible && near(h[1].margin_db, -6.5));
    CHECK(!h[2].overdrive_possible);
    CHECK(h[1].saturated_nominal && near(h[1].out_nominal_dbm, 40.0) && near(h[1].out_low_dbm, 40.0) && near(h[1].out_high_dbm, 40.0));
    CHECK(near(h[1].sigma_db, 0.0));
    CHECK(near(h[2].out_nominal_dbm, 39.0) && near(h[2].out_low_dbm, 38.7) && near(h[2].out_high_dbm, 39.3));
    CHECK(near(h[2].sigma_db, std::sqrt(0.09 / 3.0)));

    // A chain with no tolerance has a window of one point and no spread.
    ChainModel exact = shipped.model;
    exact.input_tol_db = 0.0;
    for (Stage& s : exact.stages) s.tol_db = 0.0;
    const std::vector<StageReport> e = analyze(exact);
    CHECK(near(e[2].out_nominal_dbm, 36.0) && near(e[2].out_low_dbm, 36.0) && near(e[2].out_high_dbm, 36.0) && near(e[2].sigma_db, 0.0));
    CHECK(meets_output_window(e, 36.0, 0.0));

    // Same input, same answer.
    const std::vector<StageReport> again = analyze(shipped.model);
    CHECK(near(again[2].out_high_dbm, r[2].out_high_dbm) && near(again[2].sigma_db, r[2].sigma_db));

    // Text the parser must refuse.
    const std::string head = "input_dbm=0\ninput_tol_db=0.5\n";
    const std::string stage0 = "stage.0.name=a\nstage.0.gain_db=1\nstage.0.tol_db=0\nstage.0.max_in_dbm=0\nstage.0.sat_out_dbm=10\n";
    CHECK(parse_chain_model(head + stage0).ok);
    CHECK(parse_chain_model("# comment\r\n\r\n" + head + "  " + stage0).ok);
    CHECK(refused(""));
    CHECK(refused(head));                                                  // no stage
    CHECK(refused(stage0));                                                // no input
    CHECK(refused("input_dbm=0\n" + stage0));                              // no input tolerance
    CHECK(refused(head + "input_dbm=1\n" + stage0));                       // repeated key
    CHECK(refused("input_dbm=abc\ninput_tol_db=0\n" + stage0));            // not a number
    CHECK(refused("input_dbm=1e999\ninput_tol_db=0\n" + stage0));          // not finite
    CHECK(refused("input_dbm=0\ninput_tol_db=-1\n" + stage0));             // negative tolerance
    CHECK(refused(head + stage0 + "stage.0.tol_db=1\n"));                  // repeated stage key
    CHECK(refused(head + stage0 + "stage.0.colour=red\n"));                // unknown field
    CHECK(refused(head + stage0 + "volume=3\n"));                          // unknown key
    CHECK(refused(head + stage0 + "no equals sign\n"));                    // not key=value
    CHECK(refused(head + stage0 + "stage.x.name=b\n"));                    // bad index
    CHECK(refused(head + stage0 + "stage.2.name=c\n"));                    // gap in the stages
    CHECK(refused(head + "stage.0.name=a\nstage.0.gain_db=1\n"));          // incomplete stage
    CHECK(refused(head + "stage.0.name=\nstage.0.gain_db=1\nstage.0.tol_db=0\nstage.0.max_in_dbm=0\nstage.0.sat_out_dbm=10\n"));  // empty name
    CHECK(refused(head + "stage.0.name=a\nstage.0.gain_db=1\nstage.0.tol_db=-0.1\nstage.0.max_in_dbm=0\nstage.0.sat_out_dbm=10\n"));  // negative tolerance
    return 0;
}

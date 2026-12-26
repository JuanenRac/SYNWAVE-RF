# Changelog

All notable changes to this project are documented here.

## [Unreleased]

- `include/synwave/dabmod/` is the reference DAB modulator of SYNWAVE, compared sample by sample with those of SYNWAVE-MUX and SYNWAVE-RF-ANALYZER in their tests.
- `synwave-dabmod`: several transmitters in the TII of the null symbol, each with level and delay (`--tii MAIN:SUB:DB:US`, repeated; `tii_level_db`, `tii_delay_us`, `tii_also`).
- `synwave-dabmod`: raised cosine window between symbols (`--window`, off by default) and time interleaving around the whole input for a recording played in a loop (`--loop`, off by default).
- Modulator library: capacity units kept and sub-channels going away during a reconfiguration, and priming of the time interleaver.
- A sub-channel that changes its place, size or protection goes on being interleaved, each bit with its delay, in place of starting again.

- `synwave-dabmod` uses far less processor time, with the same signal: single precision transforms and FIR filter with SSE2, AVX2 (chosen on the processor that runs) or NEON on ARM64, plain C++ elsewhere; a coder that takes eight input bits at a time; time interleaving and frame assembly on whole words; exact eighth-turn phases for the differential modulation.
- Tests of the fast transform, filter, coder and time interleaver against plain versions, also built without SIMD instructions.
- README files and architecture page (eight languages) brought up to date with what is merged.

## [0.0.2] - DAB modulator in software with SFN, TII, crest reduction and predistortion

- README (eight languages) and architecture page: what the repository does today and the current number of automated tests.
- CI: a push starts the workflow only on `main`, so a pull request is checked once.
- `synwave-dabmod` reads the time stamp (TIST) of ETI(NI) and, with `--sfn`, places each transmission frame at the instant inside the second that the stamp and the offset of the site say, for single frequency networks; the output starts on a whole second. Off by default. Nothing is transmitted.
- With `--sfn`, a frame without time stamp is silence (`sfn_mute`, on by default).
- Transmitter identification (TII) in the null symbol, mode I (`--tii MAIN:SUB`, off by default).
- Crest factor reduction by clipping and filtering (`--cfr`, off by default).
- Digital predistortion against a SIMULATED amplifier model (`--dpd`, off by default).
- Measurements of PAPR, MER and the spectrum mask before and after, in the report (`--measure`, off by default).
- The test of the protection profiles of the DAB modulator computes its sizes in the wide type they are compared in.
- `synwave-dabmod` keeps its settings in a file (`--config`, example in `docs/examples/dabmod.conf`), and each optional function has its own switch: FIR filter (on by default), the two test vector files (off) and the report (on).
- DAB modulator in software (`include/synwave/dabmod/`, program `synwave-dabmod`): from ETI(NI) to complex samples in transmission modes I to IV, written from ETSI EN 300 401, with equal and unequal error protection, at 2.048, 4.096 or 8.192 MS/s. It writes files only; no radio is opened.
- FIR low-pass (Kaiser window) for the samples of the modulator, on by default, with cutoff, length and window as options.
- Output as cf32, cs16, cs8 or cu8, and test vectors (bits of each QPSK symbol and samples in hexadecimal) to compare other designs of the modulator with. See `docs/DAB_MODULATOR.md`.
- Tests of the modulator in the four modes back to the bytes of the SIMULATED multiplex, against figures of the standard, of the filter and of the sample formats, and a check run by hand with the multiplexer and the demodulator of the other SYNWAVE repositories (`tests/chain/end_to_end.py`).
- The project manifest and the texts of the README files (eight languages) describe what the repository does today in place of calling it a skeleton.
- README (eight languages): the quick facts give the number of automated tests. The list of repositories includes SYNWAVE-IOS.

## [0.0.1] - Transmit permission rules and level chain model

- Repository skeleton: Transmit permission rule where an unknown input counts as no; tests.

### Added

- Tests from fixed seeds (`tests/test_seeded_properties.cpp`): the transmit gate over a long sequence of conditions opens only after the order was withdrawn while ready, and random level chains keep the nominal level inside the worst-case window and under saturation. Logic only; nothing is transmitted.
- The external reference is required for a DAB or single-frequency profile (`reference_required_for`), and a "local only" lock that is set or unread refuses a remote order to transmit.
- `TransmitGate`: the order to transmit counts only as a new one, seen withdrawn and then given while every condition is good; a lost condition drops the permission and it does not return by itself. See `docs/TRANSMIT_PERMISSION.md`.
- Host model of the level and gain along an RF chain (`include/synwave/level_chain.hpp`): nominal level, worst-case window and statistical spread at every stage, saturation, overdrive flags and an output-window check. The chain is read from a key=value text (`tests/chain_model.cfg`) and malformed text is refused; the numbers are placeholders for the model, not design values. Test with hand-worked values.

- Tests of the limits and failures of the level chain model (`tests/test_level_chain_limits.cpp`): the text of every refusal, values that are not finite numbers, keys and indexes that are not allowed, the largest chain the parser takes, overdrive and saturation exactly on their limits, a level already past saturation, and the edges of the output window.
- Test of every combination of the transmit conditions (`tests/test_tx_permission_table.cpp`): permission is given in exactly one of the 162.

### Changed

- README (eight languages) brought up to date from the shared sources: what is here today and the features row of the status table now say what is in the repository.
- The transmit permission now also needs the mute feedback, the supervisor heartbeat, the converter, the approved configuration, no latched fault, the external reference when the profile requires it, and an order to transmit separate from arming. Anything unknown still counts as no. The table test covers every combination of them.
- README (eight languages) and architecture page regenerated from the shared sources.
- The name and e-mail of the author are now in the file headers and in an author section of the README in the eight languages.
- README (eight languages): SYNWAVE-UPDATER added to the related repositories.
- The workflows use the newer pinned versions of the actions they call.

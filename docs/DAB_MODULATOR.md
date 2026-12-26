# synwave-dabmod: DAB modulator in software

From ETI(NI) to complex baseband samples (I/Q), written from ETSI EN 300 401 and ETS 300 799. **It only reads and writes files (or pipes): it opens no radio and nothing is transmitted.** It has been tried on SIMULATED multiplexes and in software only, never on a radio or a receiver set.

Transmission modes I, II, III and IV. Modes II to IV are those of EN 300 401 V1.4.1; later editions of the standard keep mode I only.

## Use

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
build/synwave-dabmod multiplex.eti signal.cf32
```

| Option | Meaning | Default |
|---|---|---|
| `--format cf32\|cs16\|cs8\|cu8` | interleaved I and Q, little-endian; full scale is 1.0 in `cf32` | from the name of the output |
| `--mode 1..4` | transmission mode I to IV | the MID field of the ETI |
| `--rate` | 2048000, 4096000 or 8192000 samples a second | 2048000 |
| `--level X` | RMS of the OFDM symbols, of full scale | 0.2 |
| `--cutoff HZ`, `--taps N`, `--beta X` | the FIR low-pass | 850000, 63 (125, 249 at higher rates), 5.65 |
| `--fir`, `--no-fir` | the filter on or off | on |
| `--pairs FILE`, `--no-pairs` | test vectors of the QPSK symbols, see below | off |
| `--iq-hex FILE`, `--no-iq-hex` | test vectors of the samples, see below | off |
| `--report`, `--no-report` | the report on standard error | on |
| `--sfn`, `--no-sfn` | time the frames by their time stamps, see Single frequency network | off |
| `--sfn-offset-us X` | delay of this site, -1000000 to 1000000 | 0 |
| `--sfn-mute`, `--no-sfn-mute` | silence for a frame without time stamp, while `sfn` is on | on |
| `--tii MAIN:SUB[:DB[:US]]`, `--no-tii` | transmitter identification, mode I, with the level and delay of the transmitter; give it again for further transmitters | off |
| `--window N` | raised cosine between symbols, in samples at 2.048 MS/s, 0 to half the guard interval | 0 |
| `--loop`, `--no-loop` | time interleaving around the whole input, to play the output in a loop | off |
| `--cfr`, `--no-cfr` | crest factor reduction | off |
| `--cfr-papr-db X`, `--cfr-iterations N` | clipping level above the RMS (3 to 15), passes (1 to 16) | 8, 4 |
| `--dpd`, `--no-dpd`, `--dpd-order N` | predistortion for the SIMULATED amplifier, odd order 3 to 11 | off, 9 |
| `--pa-backoff-db X`, `--pa-smoothness X`, `--pa-phase-deg X` | the SIMULATED amplifier | 9, 2, 10 |
| `--measure`, `--no-measure`, `--measure-frames N` | PAPR, MER and mask in the report, over the first N transmission frames (1 to 8) | off, 2 |
| `--config FILE` | settings kept in a file, see below | none |

A report in JSON goes to standard error: mode, ETI frames read, frames with the ERR flag set (they are modulated all the same), transmission frames, samples and values held at full scale, and one object for each of `sfn`, `tii`, `cfr`, `dpd` and `measurements` when that function is on.

## Settings file

`--config FILE` reads `key = value` lines, so that the choices stay from one run to the next; [examples/dabmod.conf](examples/dabmod.conf) lists every key with its default. Each optional function has its own switch (`fir`, `pairs`, `iq_hex`, `report`, `sfn`, `sfn_mute`, `tii`, `cfr`, `dpd`, `measure`, each `on` or `off`). The command line overrides the file. Paths of the test vector files in it are relative to its folder. A wrong line stops the program before anything is written.

## What it does

| Step | Clause of EN 300 401 |
|---|---|
| Frames of ETI(NI) read, their CRCs checked; a damaged frame ends the run | (ETS 300 799) |
| Energy dispersal | 10 |
| Convolutional code and puncturing: FIC, equal protection of sets A and B, the 64 profiles of unequal protection | 11 |
| Time interleaving, starting empty | 12 |
| Common interleaved frame, padding of the unused capacity units | 13 |
| Null symbol (zero, or TII, see below), phase reference symbol, block partitioning, QPSK, frequency interleaving, differential modulation, guard interval | 14 |
| FIR low-pass: sinc under a Kaiser window, unit gain, its delay taken out | |

A transmission frame starts at an ETI frame whose frame phase is a multiple of the number of CIFs of the mode (4, 1, 1 and 2 for modes I to IV). The first fifteen logical frames of a signal are not complete because of the time interleaving. After a gap in the frame phase the interleaving starts again. A sub-channel that changes its place, size or protection (a multiplex reconfiguration, clause 6.5) goes on being interleaved, each bit with its delay.

With the default settings the filter is flat within 0.05 dB up to 770 kHz and attenuates more than 55 dB from 930 kHz (computed from the taps by the tests). The spectrum has **not** been checked against the emission masks, which also depend on the converters and the amplifier.

## Single frequency network

With `sfn` on, the time stamp (TIST, ETS 300 799: 24 bits in units of 1/16.384 MHz inside the second) of the first ETI frame of each transmission frame says where it goes:

- Sample 0 of the output stands for a whole second, the pulse per second of a time reference. Which second is not decided by this program, and it reads no clock.
- The transmission frame starts at the instant inside the second given by its stamp plus `sfn_offset_us`, rounded to a sample. Silence is put before it as needed. All sites of a network take the same stamps; the offset is what tells them apart.
- A stamp that leaves the 96 ms grid (or that of the mode) puts in silence up to the next moment it names and is counted as `stamp_jumps`. One sample of difference is taken as rounding.
- A frame without a stamp (`FFFFFF`) is silence, null symbol and TII included, unless `sfn_mute` is off.

`synwave-muxd` of SYNWAVE-MUX writes the stamps with `time_stamps = on`. Without `sfn` the stamps are ignored.

## Transmitter identification

With `tii` on, mode I, the null symbol of every other transmission frame (those whose first logical frame has frame phase 0) carries the pattern of `tii_main` (0 to 69) on the comb `tii_sub` (0 to 23), EN 300 401 clause 14.8: 16 pairs of carriers, both of a pair with the phase of the phase reference symbol of the first, at the level of the data carriers. This is what the DAB report of SYNWAVE-RF-ANALYZER reads. Other modes are refused.

Further transmitters can be added to the same null symbol, each with its level against the data carriers (-60 to 20 dB) and its delay (-1000 to 1000 us): `--tii 12:3 --tii 40:9:-6:20`, or `tii_also = 40:9:-6:20` in the settings file. This stands for what a receiver hears of a single frequency network.

## Window and loop

`window` joins each OFDM symbol to the next with a raised cosine inside the guard interval, which lowers the sidelobes before any filter. The tail of the last symbol of a transmission frame wraps to the start of that frame.

`loop` reads the whole input first (at most 100 000 ETI frames), sends the whole transmission frames from the first frame that starts one, and primes the time interleaver with the last fifteen logical frames of that stretch, so that the file has no incomplete frames and can be played in a loop. With the FIR filter on, the first and last (taps - 1) / 2 samples are filtered against silence.

## Reference implementation

`include/synwave/dabmod/` is the reference DAB modulator of SYNWAVE. The other modulators are compared with it sample by sample in the tests of their repositories: the host model of SYNWAVE-MUX (`tests/test_reference_modulator.cpp`, the four modes, the three kinds of protection and a reconfiguration) and the one of SYNWAVE-RF-ANALYZER (`tests/test_modulator_reference.py`, the four modes, oversampling, window, loop and TII). The integer model of SYNWAVE-FPGA is compared by hand (`tests/chain/end_to_end.py`).

A program that multiplexes and modulates by itself can fill `EtiFrame` directly, with the capacity units a sub-channel keeps (`Stream::cus`) and the sub-channels that are going away (`EtiFrame::draining`) during a reconfiguration; ETI does not carry them. `Modulator::prime` fills the time interleaver without sending.

## Crest factor reduction and predistortion

`cfr` clips each OFDM symbol at `cfr_papr_db` above the RMS, removes everything outside the carriers and repeats `cfr_iterations` times. It lowers the peaks and costs modulation error ratio. It sees only the samples, so a rate of 4096000 or 8192000 is better than 2048000. The peaks grow back a little after the filter.

`dpd` puts a memoryless polynomial after the FIR filter, fitted on the first transmission frame to undo the SIMULATED amplifier: a Rapp amplitude curve (`pa_smoothness`) saturating `pa_backoff_db` above the RMS, with a phase shift up to `pa_phase_deg`. That amplifier is a model, not a description of any real part, and it has no memory. **A predistorted file only makes sense in front of the amplifier it was fitted to**; there is no feedback path from hardware. Use 8192000 samples a second, so that what the predistorter adds beside the channel is kept.

## Measurements

`measure` adds to the report, over the first `measure_frames` transmission frames, four stages: `before` (filtered, no reduction, no predistortion), `after` (what is written), and `amplifier_before` and `amplifier_after` (the same two through the SIMULATED amplifier). Each has:

- `papr_db` and `papr_9999_db`: peak and 99.99 % power against the mean, null symbols left out.
- `mer_db`: against the unfiltered, uncorrected signal, after fitting one complex gain per carrier; at most 99.
- `critical_area` and `other_cases`: the worst margin in dB against the two curves of EN 300 401 figure 66 (power in 4 kHz against the power of the block). `mask_checked_up_to_hz` is half the sample rate; beyond it nothing is seen.

These are values computed from samples in memory. No converter, amplifier or instrument has been measured.

Result for a SIMULATED multiplex of six sub-channels, mode I, at 8192000 samples a second, two transmission frames, `--cfr --cfr-papr-db 7 --dpd --measure` and the default amplifier model:

| Stage | PAPR 99.99 % (dB) | MER (dB) | Mask, critical area (dB) | Mask, other cases (dB) |
|---|---|---|---|---|
| `before` | 9.60 | 99 | +10.6 | +55.8 |
| `after` (written, predistorted) | 8.70 | 30.5 | -41.8 | -24.1 |
| `amplifier_before` | 7.95 | 31.8 | -39.0 | -15.7 |
| `amplifier_after` | 7.47 | 30.9 | -0.9 | +2.6 |

A predistorted signal is outside the mask by itself: it carries the opposite of what the amplifier adds. Behind the amplifier model the predistorter wins back about 38 dB in the critical area and still misses that curve by less than 1 dB; the MER left is what the crest factor reduction cost. With a clipping level of 8 dB or more the peaks are beyond what this amplifier can deliver at 9 dB of back off and the gain is much smaller.

## How it is checked

`ctest` runs on every change:

- `test_dabmod_settings`: the defaults, every switch, the example file and the values refused.
- `test_dabmod_figures`: figures printed in the standard (pseudo random sequence, puncturing, table 38, rows of the frequency interleaving tables, capacity units of every protection profile), the transform, the filter and the sample formats.
- `test_dabmod_chain`: SIMULATED multiplexes through the modulator in the four modes, with and without the filter, and back through a plain receiver written for the test (`tests/dabmod_support.hpp`): every FIC and every sub-channel byte for byte.

- `test_dabmod_sfn`: the time stamp read from ETI, where frames land with offsets and jumps, silence without stamp, and the carriers and phases of TII.
- `test_dabmod_fast` and `test_dabmod_scalar`: the fast transform, filter, coder and time interleaver against plain versions, with and without the SIMD instructions.
- `test_dabmod_linear`: that crest factor reduction lowers the PAPR at a bounded cost in MER with the mask kept, and that the predistorter improves MER and mask behind the SIMULATED amplifier.

The receiver of the test knows where each symbol starts and takes hard decisions on samples without noise. It **proves nothing** about synchronisation, noise or frequency errors, and it shares the carrier order and the puncturing table with the modulator. The phase reference symbol of modes II to IV is transcribed from the tables of the standard and has not been compared with any other implementation.

`tests/chain/end_to_end.py`, run by hand, covers mode I with other programs of SYNWAVE: the ETI comes from `synwave-muxd` (SYNWAVE-MUX) and is read back by `synwave-iq2eti` (SYNWAVE-RF-ANALYZER), which finds the frames by itself. It also compares the samples with the host modulators of SYNWAVE-MUX and SYNWAVE-FPGA. These programs belong to the same project; a comparison with a third-party modulator or receiver has not been made.

Result of that run for a multiplex of six sub-channels (equal protection of both sets and unequal protection), 64 logical frames, all in software:

| Check | Result |
|---|---|
| Read back by `synwave-iq2eti`: filtered, unfiltered and 8-bit (`cu8`) samples | 49 of 49 decoded frames identical in each |
| The same with SIMULATED noise (12 dB in 2.048 MHz), a frequency error of 23.4 kHz and a late start | 45 of 45 identical |
| Samples against the host modulator of SYNWAVE-MUX | relative RMS difference 4e-8 |
| Samples against the integer model of SYNWAVE-FPGA (equal protection only) | at most 1 unit of 32768 |

## Speed

The signal is computed in single precision. The transforms and the FIR filter handle several values at once: SSE2 on x86, AVX2 and FMA when the processor that runs has them (GCC and Clang builds), NEON on ARM64, and plain C++ anywhere else or with `SYNWAVE_DABMOD_NO_SIMD`. Nothing has to be configured.

Measured with `/usr/bin/time` on an x86-64 computer (AMD Ryzen 5 7520U, Ubuntu 24.04 under WSL 2, GCC 13, `Release`), for a SIMULATED multiplex of four sub-channels, 500 frames (12 s of signal), mode I, 2048000 samples a second, `cf32` to a file; the best of several runs. ODR-DabMod 2.6.0 of Ubuntu, run as a separate program on the same input, is beside it:

| | processor s per s of signal | largest memory |
|---|---|---|
| synwave-dabmod with FIR | 0.087 | 11.6 MB |
| synwave-dabmod without FIR | 0.059 | 7.2 MB |
| ODR-DabMod with its FIR | 0.237 | 43 MB |
| ODR-DabMod without FIR | 0.21 | 34 MB |

These figures belong to that computer and that signal. The NEON path has been tested on an ARM64 emulator only, which says nothing about its speed; it has not been timed on ARM hardware.

## Test vectors for another design of the modulator

Both files cover every transmission frame written, in order, one item per line, lower case hexadecimal.

- `--pairs FILE`: one digit for each QPSK symbol: `p(n) + 2 p(n + K)` (clause 14.5), for n = 0 to K - 1 inside each OFDM symbol l = 2 to L. These are the bits before the frequency interleaving, so they compare everything up to the block partitioning with exact equality. Mode I: 75 x 1536 = 115 200 lines a transmission frame.
- `--iq-hex FILE`: eight digits for each sample, I then Q, each a signed 16-bit number in two's complement (the `cs16` value, full scale 32768), null symbol included, **before the filter**, at the sample rate chosen. Mode I at 2.048 MS/s: 196 608 lines a transmission frame.

The format is that of `tx_pairs.hex` and `tx_iq.hex` of the DAB test benches of SYNWAVE-FPGA. To match the scale of its integer model in mode I use `--level 0.1530931` (128 x sqrt(1536) / 32768) at 2.048 MS/s. The samples of an integer transform differ from these by rounding, so compare them with a tolerance of a few units.

Conventions to match: the first transmission frame starts at the first ETI frame with a valid frame phase, the time interleaver starts with zeros, and the input is the ETI(NI) file itself.

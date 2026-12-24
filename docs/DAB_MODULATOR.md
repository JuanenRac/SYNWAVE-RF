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
| `--config FILE` | settings kept in a file, see below | none |

A report in JSON goes to standard error: mode, ETI frames read, frames with the ERR flag set (they are modulated all the same), transmission frames, samples and values held at full scale.

## Settings file

`--config FILE` reads `key = value` lines, so that the choices stay from one run to the next; [examples/dabmod.conf](examples/dabmod.conf) lists every key with its default. Each optional function has its own switch (`fir`, `pairs`, `iq_hex`, `report`, each `on` or `off`). The command line overrides the file. Paths of the test vector files in it are relative to its folder. A wrong line stops the program before anything is written.

## What it does

| Step | Clause of EN 300 401 |
|---|---|
| Frames of ETI(NI) read, their CRCs checked; a damaged frame ends the run | (ETS 300 799) |
| Energy dispersal | 10 |
| Convolutional code and puncturing: FIC, equal protection of sets A and B, the 64 profiles of unequal protection | 11 |
| Time interleaving, starting empty | 12 |
| Common interleaved frame, padding of the unused capacity units | 13 |
| Null symbol (all zero, no TII), phase reference symbol, block partitioning, QPSK, frequency interleaving, differential modulation, guard interval | 14 |
| FIR low-pass: sinc under a Kaiser window, unit gain, its delay taken out | |

A transmission frame starts at an ETI frame whose frame phase is a multiple of the number of CIFs of the mode (4, 1, 1 and 2 for modes I to IV). The first fifteen logical frames of a signal are not complete because of the time interleaving. After a gap in the frame phase the interleaving starts again.

With the default settings the filter is flat within 0.05 dB up to 770 kHz and attenuates more than 55 dB from 930 kHz (computed from the taps by the tests). The spectrum has **not** been checked against the emission masks, which also depend on the converters and the amplifier.

## How it is checked

`ctest` runs on every change:

- `test_dabmod_settings`: the defaults, every switch, the example file and the values refused.
- `test_dabmod_figures`: figures printed in the standard (pseudo random sequence, puncturing, table 38, rows of the frequency interleaving tables, capacity units of every protection profile), the transform, the filter and the sample formats.
- `test_dabmod_chain`: SIMULATED multiplexes through the modulator in the four modes, with and without the filter, and back through a plain receiver written for the test (`tests/dabmod_support.hpp`): every FIC and every sub-channel byte for byte.

The receiver of the test knows where each symbol starts and takes hard decisions on samples without noise. It **proves nothing** about synchronisation, noise or frequency errors, and it shares the carrier order and the puncturing table with the modulator. The phase reference symbol of modes II to IV is transcribed from the tables of the standard and has not been compared with any other implementation.

`tests/chain/end_to_end.py`, run by hand, covers mode I with other programs of SYNWAVE: the ETI comes from `synwave-muxd` (SYNWAVE-MUX) and is read back by `synwave-iq2eti` (SYNWAVE-RF-ANALYZER), which finds the frames by itself. It also compares the samples with the host modulators of SYNWAVE-MUX and SYNWAVE-FPGA. These programs belong to the same project; a comparison with a third-party modulator or receiver has not been made.

Result of that run for a multiplex of six sub-channels (equal protection of both sets and unequal protection), 64 logical frames, all in software:

| Check | Result |
|---|---|
| Read back by `synwave-iq2eti`: filtered, unfiltered and 8-bit (`cu8`) samples | 49 of 49 decoded frames identical in each |
| The same with SIMULATED noise (12 dB in 2.048 MHz), a frequency error of 23.4 kHz and a late start | 45 of 45 identical |
| Samples against the host modulator of SYNWAVE-MUX | relative RMS difference 4e-8 |
| Samples against the integer model of SYNWAVE-FPGA (equal protection only) | at most 1 unit of 32768 |

## Test vectors for another design of the modulator

Both files cover every transmission frame written, in order, one item per line, lower case hexadecimal.

- `--pairs FILE`: one digit for each QPSK symbol: `p(n) + 2 p(n + K)` (clause 14.5), for n = 0 to K - 1 inside each OFDM symbol l = 2 to L. These are the bits before the frequency interleaving, so they compare everything up to the block partitioning with exact equality. Mode I: 75 x 1536 = 115 200 lines a transmission frame.
- `--iq-hex FILE`: eight digits for each sample, I then Q, each a signed 16-bit number in two's complement (the `cs16` value, full scale 32768), null symbol included, **before the filter**, at the sample rate chosen. Mode I at 2.048 MS/s: 196 608 lines a transmission frame.

The format is that of `tx_pairs.hex` and `tx_iq.hex` of the DAB test benches of SYNWAVE-FPGA. To match the scale of its integer model in mode I use `--level 0.1530931` (128 x sqrt(1536) / 32768) at 2.048 MS/s. The samples of an integer transform differ from these by rounding, so compare them with a tolerance of a few units.

Conventions to match: the first transmission frame starts at the first ETI frame with a valid frame phase, the time interleaver starts with zeros, and the input is the ETI(NI) file itself.

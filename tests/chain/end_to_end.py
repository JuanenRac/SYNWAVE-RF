#!/usr/bin/env python3
# =============================================================================
# SYNWAVE - tests/chain/end_to_end.py
# Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
# GPL-3.0-or-later - see LICENSE
# =============================================================================
"""End to end check of synwave-dabmod with the other SYNWAVE programs, run by hand on a computer; the CI does not run it.

The ETI(NI) comes from synwave-muxd (SYNWAVE-MUX), synwave-dabmod makes the I/Q and synwave-iq2eti (SYNWAVE-RF-ANALYZER)
reads it back; the data of every sub-channel has to be identical. The sub-channels carry SIMULATED random bytes. Nothing is
transmitted. Optionally the samples are also compared with the host modulators of SYNWAVE-MUX and SYNWAVE-FPGA.

    python tests/chain/end_to_end.py --dabmod PATH --muxd PATH --iq2eti PATH --analyzer CHECKOUT [--fpga-vectors PATH]
"""
from __future__ import annotations

import argparse
import array
import cmath
import json
import math
import random
import subprocess
import sys
import tempfile
from pathlib import Path

FRAMES = 64  # logical frames: sixteen transmission frames of mode I
#: (sub-channel, kbit/s, protection, level)
MIXED = ((1, 64, "eep-a", 3), (2, 32, "eep-a", 1), (5, 48, "uep", 3), (9, 96, "eep-b", 2), (11, 128, "uep", 5),
         (20, 8, "eep-a", 2))
EEP_ONLY = tuple(row for row in MIXED if row[2] != "uep")


def fail(message: str) -> None:
    raise SystemExit(f"END_TO_END=FAIL {message}")


def make_eti(muxd: Path, work: Path, rows: tuple) -> Path:
    source = random.Random(5150)
    ensemble = "[ensemble]\nid = 4FFF\nlabel = SYNWAVE Lab\nshort_label = SYNWAVE\nalarm = off\n"
    settings = "multiplex_file = mux.cfg\neti_file = mux.eti\niq_file = mux.cf32\niq_format = cf32\npace = fast\n"
    settings += f"max_frames = {FRAMES}\ntime_stamps = off\n"
    for ident, rate, protection, level in rows:
        ensemble += f"\n[subchannel {ident}]\nbitrate_kbps = {rate}\nprotection = {protection}\nlevel = {level}\n"
        (work / f"input{ident}.bin").write_bytes(source.randbytes(rate * 3 * FRAMES))
        settings += f"input.{ident} = file:input{ident}.bin\n"
    for number, (ident, _, protection, _) in enumerate(rows):
        ensemble += f"\n[service {0x4001 + number:X}]\nlabel = Radio {number + 1}\nshort_label = R{number + 1}\n"
        ensemble += f"component = {ident} {'dab' if protection == 'uep' else 'dab+'}\n"
    (work / "mux.cfg").write_text(ensemble, encoding="ascii")
    (work / "muxd.conf").write_text(settings, encoding="ascii")
    done = subprocess.run([str(muxd), "--config", str(work / "muxd.conf")], capture_output=True, text=True, timeout=300, check=False)
    eti = work / "mux.eti"
    if done.returncode != 0 or not eti.is_file() or eti.stat().st_size != FRAMES * 6144:
        fail(f"synwave-muxd: {done.stderr}{done.stdout}")
    return eti


def run(command: list) -> dict:
    done = subprocess.run([str(part) for part in command], capture_output=True, text=True, timeout=900, check=False)
    if done.returncode != 0:
        fail(f"{Path(command[0]).name}: {done.stderr}")
    return json.loads(done.stderr.strip().splitlines()[-1]) if "{" in done.stderr else {}


def samples_of(path: Path) -> list[complex]:
    words = array.array("f")
    words.frombytes(path.read_bytes())
    return [complex(words[n], words[n + 1]) for n in range(0, len(words), 2)]


def difference(ours: Path, theirs: Path) -> float:
    """RMS of the difference over RMS of the reference, after the one complex gain that fits best."""
    a, b = samples_of(ours), samples_of(theirs)
    if len(a) != len(b):
        fail(f"{len(a)} samples against {len(b)} of {theirs.name}")
    gain = sum(x * y.conjugate() for x, y in zip(a, b, strict=True)) / sum(abs(y) ** 2 for y in b)
    error = sum(abs(x - gain * y) ** 2 for x, y in zip(a, b, strict=True))
    return (error / sum(abs(gain * y) ** 2 for y in b)) ** 0.5


def impair(samples: list[complex], path: Path, snr_db: float, offset_hz: float, delay: int) -> None:
    """SIMULATED faults: a late start, a frequency error and white noise (SNR in the whole 2.048 MHz), with a fixed seed."""
    power = sum(abs(v) ** 2 for v in samples) / len(samples)
    sigma = math.sqrt(power * 10.0 ** (-snr_db / 10.0) / 2.0)
    step = 2.0 * math.pi * offset_hz / 2_048_000
    source = random.Random(3)
    out = array.array("f")
    for n, value in enumerate(samples[-delay:] + samples[:-delay]):
        value = value * cmath.rect(1.0, step * n) + complex(source.gauss(0.0, sigma), source.gauss(0.0, sigma))
        out.append(value.real)
        out.append(value.imag)
    path.write_bytes(out.tobytes())


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    for name in ("--dabmod", "--muxd", "--iq2eti", "--analyzer"):
        parser.add_argument(name, type=Path, required=True)
    parser.add_argument("--fpga-vectors", type=Path, help="tests/chain/fpga_vectors.cpp of the analyzer, built against SYNWAVE-FPGA")
    options = parser.parse_args()
    for name in ("dabmod", "muxd", "iq2eti", "analyzer", "fpga_vectors"):
        if getattr(options, name) is not None:
            setattr(options, name, getattr(options, name).resolve())
    sys.path.insert(0, str(options.analyzer / "tests" / "chain"))
    import compare_eti

    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        eti = make_eti(options.muxd, work, MIXED)
        original = compare_eti.frames_of(str(eti))

        def decode(name: str, recording: Path) -> None:
            decoded = work / f"{name}.eti"
            report = run([options.iq2eti, recording, decoded])
            totals = compare_eti.compare(original, compare_eti.frames_of(str(decoded)))
            print(f"{name}: {totals['identical']} identical of {totals['decoded_frames']} decoded frames, "
                  f"MER {report.get('mer_db')} dB, FIB CRC errors {report.get('fib_crc_errors')}")
            if totals["decoded_frames"] < FRAMES - 19 or totals["identical"] != totals["decoded_frames"]:
                fail(f"{name}: {totals}")

        for name, suffix, extra in (("filtered", "cf32", []), ("unfiltered", "cf32", ["--no-fir"]), ("eight-bit", "cu8", [])):
            recording = work / f"{name}.{suffix}"
            run([options.dabmod, eti, recording, *extra])
            decode(name, recording)

        clean = samples_of(work / "filtered.cf32")
        impaired = work / "impaired.cf32"
        impair(clean, impaired, snr_db=12.0, offset_hz=-23_400.0, delay=7000)
        decode("noise, frequency error and late start", impaired)

        value = difference(work / "unfiltered.cf32", work / "mux.cf32")
        print(f"against the modulator of SYNWAVE-MUX: difference {value:.2e}")
        if value > 1e-5:
            fail("the samples differ from those of SYNWAVE-MUX")

        if options.fpga_vectors is not None:
            eti = make_eti(options.muxd, work, EEP_ONLY)
            run([options.dabmod, eti, work / "eep.cs16", "--no-fir", "--level", "0.1530931"])
            run([options.fpga_vectors, eti, work / "fpga.cf32"])
            words = array.array("h")
            words.frombytes((work / "eep.cs16").read_bytes())
            theirs = samples_of(work / "fpga.cf32")
            if len(words) != 2 * len(theirs):
                fail("the model of SYNWAVE-FPGA gives another number of samples")
            worst = max(max(abs(words[2 * n] - v.real * 32768), abs(words[2 * n + 1] - v.imag * 32768)) for n, v in enumerate(theirs))
            print(f"against the integer model of SYNWAVE-FPGA: largest difference {worst:.0f} of 32768")
            if worst > 8:
                fail("the samples differ from those of the model of SYNWAVE-FPGA")
    print("END_TO_END=PASS")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

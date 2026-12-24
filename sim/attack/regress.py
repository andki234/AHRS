# SPDX-License-Identifier: GPL-3.0-or-later
"""Failures found earlier, as permanent tests: how many of 48 flights are hazardous now, and how many may be.
Usage: .venv/Scripts/python sim/attack/regress.py [FIRST_SEED]"""
import os
import pathlib
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "sim"))
import hostcc  # noqa: E402  the path is set above

N = 48
# text, case, most hazardous flights allowed for eskf and robust; None: known weakness, only shown
CASES = [
    ("glide in calm air, no GPS", "gps=0 pwr=0 dur=300", 0, 0),
    ("very smooth glide, no GPS", "gps=0 pwr=0 calm=0.2 bank=0.4 dur=900", 0, 0),
    ("stop on the taxiway, no GPS", "gps=0 fl=5 bump=1", 0, 0),
    ("IMU data stops in a turn", "it=20 stop=5 bank=20", 0, 0),
    ("GPS repeats an old fix", "gt=20 gd=30 gfrz=1 bank=20 rr=6", 0, 0),
    ("long steep turns with GPS", "bank=40 dur=300 rep=3 acal=0", 0, 0),
    ("long steep turns, no GPS", "bank=40 dur=300 rep=4 gps=0 turb=0.5 mhard=1", 2, 2),
    ("start 20 s before take-off, no GPS", "stand=20 gps=0 dur=120", 0, 0),
    ("start 3 s before take-off, no GPS", "stand=3 gps=0", 0, None),
    ("start in the take-off run, no GPS", "stand=1 gps=0", None, None),
    ("GPS velocity 0.5 s late", "bank=35 glag=0.5", None, None),
    ("gyro bias step 0.2 deg/s, no GPS", "it=20 igx=0.2 bank=20 gps=0", None, None),
]


def main():
    first = int(sys.argv[1]) if len(sys.argv) > 1 else 1
    out = ROOT / "sim/out/attack/regress"
    out.mkdir(parents=True, exist_ok=True)
    core = ROOT / "components/nav_core"
    exe = str(out / "attack.exe")
    if hostcc.build(exe, [str(ROOT / "sim/attack/attack.c"), *map(str, core.glob("engine_eskf*.c")),
                           str(core / "engine_robust.c")]):
        sys.exit("build failed")

    def run(job):
        case, seed = job
        text = subprocess.run([exe, "run", f"seed={seed}", *case.split()], capture_output=True, text=True,
                              check=False).stdout  # a missing result is reported below
        return {m[1]: float(m[2]) for m in re.finditer(r"^\s*(eskf|robust) .*?HAZ ([\d.]+)s", text, re.M)}

    failed = False
    with ThreadPoolExecutor(max(1, (os.cpu_count() or 4) - 2)) as pool:
        for text, case, *limits in CASES:
            rows = list(pool.map(run, [(case, first + i) for i in range(N)]))
            line = f"{text:36}"
            for engine, limit in zip(("eskf", "robust"), limits, strict=True):
                if any(engine not in r for r in rows):
                    sys.exit(f"no result: {case}")
                n, secs = sum(r[engine] > 0 for r in rows), sum(r[engine] for r in rows)
                bad = limit is not None and n > limit
                failed |= bad
                line += f" {engine} {n:2}/{N} {secs:6.0f} s {'FAIL' if bad else 'known' if limit is None else 'ok':5}"
            print(line, flush=True)
    sys.exit("FAILED" if failed else 0)


if __name__ == "__main__":
    main()

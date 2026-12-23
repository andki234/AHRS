# SPDX-License-Identifier: GPL-3.0-or-later
"""Short time trace of the robust engine. Usage: tr.py SCENARIO SEED GPS [every_s] [t0] [t1]"""
import csv
import pathlib
import subprocess
import sys

exe = pathlib.Path(__file__).resolve().parent.parent / "out/robust/judge.exe"
sc, seed, gps = sys.argv[1:4]
every, t0, t1 = (float(x) for x in (sys.argv[4:] + ["10", "0", "1e9"][len(sys.argv) - 4:]))
p = subprocess.run([exe, "--scenario", sc, "--engine", "robust", "--seed", seed, "--gps", gps, "--csv"],
                   capture_output=True, text=True, check=True)
keys = ("t roll pitch yaw airspeed mode est_roll est_pitch tilt_err tilt_sigma "
        "heading_valid heading_err heading_sigma bias_x bias_y bias_z").split()
print(" ".join(f"{k[:8]:>8}" for k in keys))
nxt = t0
for row in csv.DictReader(p.stdout.splitlines()):
    t = float(row["t"])
    if nxt <= t <= t1:
        nxt = t + every
        print(" ".join(f"{float(row[k]):8.2f}" for k in keys))
sys.stderr.write(p.stderr)

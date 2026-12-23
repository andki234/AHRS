# SPDX-License-Identifier: GPL-3.0-or-later
"""Condensed trace of one simulated flight.
Usage: .venv/Scripts/python sim/dev_eskf/trace.py SCENARIO SEED GPS(0|1) [STEP_S [FROM_S [TO_S]]]"""
import csv
import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
scenario, seed, gps, *rest = sys.argv[1:]
step, t0, t1 = [float(x) for x in rest] + [10.0, 0.0, 1e9][len(rest):]
out = subprocess.run([str(ROOT / "sim/out/eskf/judge.exe"), "--scenario", scenario, "--engine", "eskf", "--seed", seed,
                      "--gps", gps, "--csv"], capture_output=True, text=True, check=True).stdout
print("     t   roll  pitch   yaw | mode  dRoll dPitch  tilt  max sigma | hv  herr hsig | poserr possig |  bias dps")
nxt, worst = t0, 0.0
for r in csv.DictReader(out.splitlines()):
    v = {k: float(x) for k, x in r.items()}
    worst = max(worst, v["tilt_err"])
    if v["t"] < nxt or v["t"] > t1:
        continue
    print(f"{v['t']:6.1f} {v['roll']:6.1f} {v['pitch']:6.1f} {v['yaw']:5.0f} | {int(v['mode'])} "
          f"{v['est_roll'] - v['roll']:8.2f} {v['est_pitch'] - v['pitch']:6.2f} {v['tilt_err']:5.2f} {worst:5.2f} "
          f"{v['tilt_sigma']:5.2f} | {int(v['heading_valid'])} {v['heading_err']:6.1f} {v['heading_sigma']:5.1f} | "
          f"{v['pos_err']:6.1f} {v['pos_sigma']:6.1f} | {v['bias_x']:6.3f} {v['bias_y']:6.3f} {v['bias_z']:6.3f}")
    nxt, worst = v["t"] + step, 0.0

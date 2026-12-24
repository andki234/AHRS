# SPDX-License-Identifier: GPL-3.0-or-later
"""The wind and the airspeed that the filter works out, against the truth of the simulator.
Usage: .venv/Scripts/python sim/air.py [LOG ...] [--seeds 24] [--first 1] [--limit SIGMA]

LOG: flights that igc.py has prepared, sim/out/igc/*.txt. Without any: the made-up flights of phases.py.
Errors are in km/h, while the values are shown and the aircraft flies: near the ground the simulator has no wind.
 --limit tries another sigma in m/s than the filter's own.
Fails if a shown value is wrong by more than 20 km/h and three times its sigma."""
import argparse
import math
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

import run
from phases import FLIGHTS

WRONG = 20 / 3.6


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("logs", nargs="*")
    p.add_argument("--seeds", type=int, default=24)
    p.add_argument("--first", type=int, default=1)
    p.add_argument("--limit", type=float)
    a = p.parse_args()
    exe = run.SIM / "out/air/judge.exe"
    if not run.build(exe, ["eskf"]):
        sys.exit("build failed")
    if a.logs:
        flights = [("any_log", 1, log) for log in a.logs]
    else:
        flights = [f for kind in FLIGHTS.values() for f in kind if f[1]]

    def fly(job):
        (scenario, gps, name), seed = job
        text = subprocess.run([exe, "--air", "--scenario", scenario, "--engine", "eskf", "--gps", str(gps), "--seed",
                               str(seed)], capture_output=True, text=True, check=True,
                              env={**os.environ, "AHS_LOG": name}).stdout
        return [[float(x) for x in row.split(",")] for row in text.splitlines()]

    jobs = [(f, a.first + i) for f in flights for i in range(a.seeds)]
    with ThreadPoolExecutor(max(1, (os.cpu_count() or 4) - 2)) as pool:
        done = list(pool.map(fly, jobs))
    print("shown % | airspeed error: mean  95 %   max | wind error:  95 %   max | wrong without warning, s")
    bad = 0
    for flight in flights:
        speed, wind, seconds, wrong = [], [], 0, 0
        for job, rows in zip(jobs, done, strict=True):
            if job[0] != flight:
                continue
            for _, valid, v, wn, we, sigma, true_v, true_n, true_e, windy in rows:
                if windy < 0.98:
                    continue
                seconds += 1
                if valid and (a.limit is None or sigma < a.limit):
                    speed.append(abs(v - true_v))
                    wind.append(math.hypot(wn - true_n, we - true_e))
                    wrong += max(speed[-1], wind[-1]) > max(WRONG, 3 * sigma)
        bad += wrong
        speed.sort()
        wind.sort()
        if speed:
            n = len(speed)
            print(f"{100 * n / seconds:7.0f} |{sum(speed) / n * 3.6:21.1f}{speed[n * 95 // 100] * 3.6:6.1f}"
                  f"{speed[-1] * 3.6:6.1f} |{wind[n * 95 // 100] * 3.6:18.1f}{wind[-1] * 3.6:6.1f} |{wrong:6}"
                  f"  {flight[2]}")
        else:
            print(f"{0:7} |{'-':>21}{'-':>6}{'-':>6} |{'-':>18}{'-':>6} |{0:6}  {flight[2]}")
    sys.exit(f"FAILED: wrong wind or airspeed shown for {bad} s" if bad else 0)


if __name__ == "__main__":
    main()

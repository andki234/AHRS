# SPDX-License-Identifier: GPL-3.0-or-later
"""A slow aeroplane from standstill to 300 km/h and back: the largest errors in each part of the flight.
Usage: .venv/Scripts/python sim/phases.py [--engine eskf] [--seeds 24] [--first 1]
Fails if a wrong attitude (more than 5 degrees) is shown while the filter's own doubt is below a third of it."""
import argparse
import csv
import os
import subprocess
import sys
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor

import run

FLIGHTS = (("low_full", 1, "GPS all the time"), ("low_full", 0, "No GPS at all"), ("low_run", 1, "GPS lost in the take-off run"),
           ("low_only", 1, "Below 85 km/h, GPS all the time"), ("low_only", 0, "Below 85 km/h, no GPS at all"),
           ("low_slow", 1, "GPS lost in slow turns"), ("low_turn", 1, "GPS lost in a long turn, 180 km/h"))
FIELDS = ("scenario", "gps", "seed", "engine", "phase", "mag", "seconds", "shown", "roll", "pitch", "tilt", "wrong",
          "hazard", "heading_valid", "heading")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--engine", default="eskf")
    p.add_argument("--seeds", type=int, default=24)
    p.add_argument("--first", type=int, default=1)
    a = p.parse_args()
    exe = run.SIM / "out/phases/judge.exe"
    if not run.build(exe, [] if a.engine == "baseline" else [a.engine]):
        sys.exit("build failed")

    def fly(job):
        (scenario, gps, _), seed = job
        out = subprocess.run([exe, "--phases", "--scenario", scenario, "--engine", a.engine, "--gps", str(gps),
                              "--seed", str(seed)], capture_output=True, text=True, check=True).stdout
        return list(csv.DictReader(out.splitlines(), FIELDS))

    jobs = [(f, a.first + i) for f in FLIGHTS for i in range(a.seeds)]
    with ThreadPoolExecutor(max(1, (os.cpu_count() or 4) - 2)) as pool:
        done = list(pool.map(fly, jobs))
    total = 0
    for flight in FLIGHTS:
        parts = defaultdict(list)
        for (f, _), rows in zip(jobs, done, strict=True):
            if f == flight:
                for r in rows:
                    parts[r["phase"]].append(r)
        print(f"\n{flight[2]}: {a.seeds} flights, engine {a.engine}\n"
              "part        largest error, deg          shown | wrong > 5 deg shown       | valid heading\n"
              "              roll  pitch  heading*         % |  s in all  not warned  flights |       %")
        for name, rows in parts.items():
            def values(key, rows=rows):
                return [float(r[key]) for r in rows]
            good = [float(r["heading"]) for r in rows if r["mag"] == "1" and float(r["heading_valid"]) > 0]
            hazard = values("hazard")
            total += sum(hazard)
            print(f"{name:10} {max(values('roll')):7.1f}{max(values('pitch')):7.1f}"
                  f"{f'{max(good):9.1f}' if good else '        -'}  {100 * sum(values('shown')) / len(rows):9.0f} |"
                  f"{sum(values('wrong')):10.1f}{sum(hazard):12.1f}{sum(h > 0 for h in hazard):9} |"
                  f"{100 * sum(values('heading_valid')) / len(rows):8.0f}")
    print("\n* only while the filter calls it valid, flights with a calibrated compass")
    sys.exit(f"FAILED: wrong attitude shown without a warning for {total:.1f} s" if total else 0)


if __name__ == "__main__":
    main()

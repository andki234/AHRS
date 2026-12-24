# SPDX-License-Identifier: GPL-3.0-or-later
"""Whole flights from standstill to standstill: the largest errors in each part.
Usage: .venv/Scripts/python sim/phases.py [any|low] [--engine eskf] [--bench] [--seeds 24] [--first 1] [--brief]

any: every kind of aircraft. Lift-off at 40 to 130 km/h, a wing low on the ground, tow or winch, circling, strong wind.
low: a light aeroplane that lifts off at 50 to 60 km/h and flies up to 300 km/h.
Fails if a wrong attitude (over 5 degrees) or heading (over 10) is shown while the filter's doubt is below a third
of it."""
import argparse
import csv
import os
import subprocess
import sys
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor

import run

FLIGHTS = {
    "low": (("low_full", 1, "GPS all the time"), ("low_full", 0, "No GPS at all"),
            ("low_run", 1, "GPS lost in the take-off run"), ("low_only", 1, "Below 85 km/h, GPS all the time"),
            ("low_only", 0, "Below 85 km/h, no GPS at all"), ("low_slow", 1, "GPS lost in slow turns"),
            ("low_turn", 1, "GPS lost in a long turn, 180 km/h")),
    "any": (("any_tow", 1, "Tow, GPS all the time"), ("any_tow", 0, "Tow, no GPS at all"),
            ("any_winch", 1, "Winch, GPS all the time"), ("any_winch", 0, "Winch, no GPS at all"),
            ("any_t_run", 1, "Tow, GPS lost in the take-off run"),
            ("any_w_run", 1, "Winch, GPS lost in the take-off run"),
            ("any_circle", 1, "Tow, GPS lost while circling"), ("any_wind", 1, "Winch, GPS lost against the wind"),
            ("any_late", 1, "Tow, first GPS position in flight"),
            ("any_iron", 1, "Tow, compass disturbed, GPS all the time"),
            ("any_iron", 0, "Tow, compass disturbed, no GPS"),
            ("any_i_run", 1, "Winch, compass disturbed, GPS lost in the take-off run")),
}
FIELDS = ("scenario", "gps", "seed", "engine", "phase", "mag", "seconds", "shown", "roll", "pitch", "tilt", "wrong",
          "hazard", "heading_valid", "heading", "heading_wrong", "heading_hazard", "jump")
HEAD = ("                    largest error, deg            shown | wrong > 5 deg shown       | heading, while valid\n"
        "                      roll  pitch  heading*   jump*   % |  s in all  not warned  flights | valid %  > 15 deg,"
        " s  not warned, s")


def line(name, rows):
    def values(key):
        return [float(r[key]) for r in rows]

    def total(key):
        return sum(values(key))

    good = [r for r in rows if r["mag"] == "1" and float(r["heading_valid"]) > 0]
    heading = f"{max(float(r['heading']) for r in good):9.1f}{max(float(r['jump']) for r in good):8.1f}" if good else \
        "        -       -"
    flights = len({(r["scenario"], r["gps"], r["seed"]) for r in rows if float(r["hazard"]) > 0})
    shown = sum(float(r["shown"]) * float(r["seconds"]) for r in rows) / total("seconds")
    valid = sum(float(r["heading_valid"]) * float(r["seconds"]) for r in rows) / total("seconds")
    return (f"{name:18} {max(values('roll')):7.1f}{max(values('pitch')):7.1f}{heading} {100 * shown:5.0f} |"
            f"{total('wrong'):10.1f}{total('hazard'):12.1f}{flights:9} |{100 * valid:8.0f}"
            f"{total('heading_wrong'):13.1f}{total('heading_hazard'):15.1f}")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("kind", nargs="?", choices=FLIGHTS, default="any")
    p.add_argument("--engine", default="eskf")
    p.add_argument("--bench", action="store_true", help="use sim/out/bench/judge.exe, made by run.py --bench")
    p.add_argument("--brief", action="store_true", help="one line for each kind of flight")
    p.add_argument("--seeds", type=int, default=24)
    p.add_argument("--first", type=int, default=1)
    a = p.parse_args()
    exe = run.SIM / ("out/bench/judge.exe" if a.bench else f"out/phases/judge_{a.engine}.exe")
    if not a.bench and not run.build(exe, [] if a.engine == "baseline" else [a.engine]):
        sys.exit("build failed")

    def fly(job):
        (scenario, gps, _), seed = job
        out = subprocess.run([exe, "--phases", "--scenario", scenario, "--engine", a.engine, "--gps", str(gps),
                              "--seed", str(seed)], capture_output=True, text=True, check=True).stdout
        return list(csv.DictReader(out.splitlines(), FIELDS))

    flights = FLIGHTS[a.kind]
    jobs = [(f, a.first + i) for f in flights for i in range(a.seeds)]
    with ThreadPoolExecutor(max(1, (os.cpu_count() or 4) - 2)) as pool:
        done = list(pool.map(fly, jobs))
    total = heading = 0
    if a.brief:
        print(HEAD)
    for flight in flights:
        rows = [r for (f, _), part in zip(jobs, done, strict=True) if f == flight for r in part]
        total += sum(float(r["hazard"]) for r in rows)
        heading += sum(float(r["heading_hazard"]) for r in rows)
        if a.brief:
            print(f"{line('', rows)}  {flight[2]}")
            continue
        parts = defaultdict(list)
        for r in rows:
            parts[r["phase"]].append(r)
        print(f"\n{flight[2]}: {a.seeds} flights, engine {a.engine}\n{HEAD}")
        for name, part in parts.items():
            print(line(name, part))
    print("\n* flights with a calibrated compass; jump: largest change of the error within one second")
    sys.exit(f"FAILED: shown without a warning: wrong attitude for {total:.1f} s, wrong heading for {heading:.1f} s"
             if total or heading else 0)


if __name__ == "__main__":
    main()

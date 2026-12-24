# SPDX-License-Identifier: GPL-3.0-or-later
"""Fly real glider flights in the simulator: speed, turns and climb come from flight recorder files (IGC).
Usage: .venv/Scripts/python sim/igc.py FILE.igc [FILE.igc ...] [--engine eskf] [--seeds 4] [--first 1]

The files are not part of this project: they name pilots. Take your own, or some whose owner allows it.
A recorder writes only positions. Bank and airspeed are calculated from them, for balanced turns and a wind that is
found from the circles. So the way of flying is real, and all sensor data is simulated."""
import argparse
import csv
import math
import os
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

import run
from phases import FIELDS, HEAD, line

G = 9.81
RECORD = re.compile(r"B(\d\d)(\d\d)(\d\d)(\d\d)(\d{5})([NS])(\d{3})(\d{5})([EW])A(-?\d{4,5})(\d{5}|-\d{4})")
FLIGHTS = (("any_log", 1, "GPS all the time"), ("any_log_lost", 1, "GPS lost for good"),
           ("any_log", 0, "No GPS at all"))


def read(path):
    """[(s, m north, m east, m up)]"""
    out, first, day = [], None, 0
    with open(path, encoding="latin-1") as f:
        for m in filter(None, map(RECORD.match, f)):
            h, mi, s, a, b, ns, c, d, ew, baro, gps = m.groups()
            lat = (int(a) + int(b) / 6e4) * (1 if ns == "N" else -1)
            lon = (int(c) + int(d) / 6e4) * (1 if ew == "E" else -1)
            first = first or (lat, lon)
            t = int(h) * 3600 + int(mi) * 60 + int(s) + day
            if out and t < out[-1][0] - 43200:
                day, t = day + 86400, t + 86400
            if not out or t > out[-1][0]:
                out.append((t, (lat - first[0]) * 111200, (lon - first[1]) * 111200 * math.cos(math.radians(first[0])),
                            float(baro if int(baro) else gps)))
    return out


def every_second(points):
    """Smooth curve through the points, one value for each second. Longer gaps are cut out."""
    out = []
    for i in range(1, len(points) - 2):
        a, b, c, d = points[i - 1:i + 3]
        n = c[0] - b[0]
        if n > 10:
            continue
        for k in range(n):
            u, row = k / n, []
            for j in (1, 2, 3):
                m0, m1 = ((q[j] - p[j]) / min(q[0] - p[0], 3 * n) * n for p, q in ((a, c), (b, d)))
                row.append((2 * u**3 - 3 * u**2 + 1) * b[j] + (u**3 - 2 * u**2 + u) * m0 +
                           (3 * u**2 - 2 * u**3) * c[j] + (u**3 - u**2) * m1)
            out.append(row)
    return out


def smooth(x, sigma):
    n = math.ceil(3 * sigma)
    w = [math.exp(-0.5 * (k / sigma) ** 2) for k in range(-n, n + 1)]
    return [sum(wk * x[min(len(x) - 1, max(0, i + k))] for k, wk in enumerate(w, -n)) / sum(w) for i in range(len(x))]


def circle(points):
    """Middle of the circle that fits best through these velocities: the wind."""
    n = len(points)
    mx, my = sum(p[0] for p in points) / n, sum(p[1] for p in points) / n
    sxx = syy = sxy = sxz = syz = 0.0
    for px, py in points:
        x, y = px - mx, py - my
        z = x * x + y * y
        sxx, syy, sxy, sxz, syz = sxx + x * x, syy + y * y, sxy + x * y, sxz + x * z, syz + y * z
    det = 2 * (sxx * syy - sxy * sxy)
    return mx + (sxz * syy - syz * sxy) / det, my + (syz * sxx - sxz * sxy) / det


def turned(v):
    """Radians between neighbours of a row of velocities."""
    return [math.atan2(a[0] * b[1] - a[1] * b[0], a[0] * b[0] + a[1] * b[1]) for a, b in zip(v, v[1:], strict=False)]


def flown(path):
    """[(airspeed m/s, bank deg, climb angle deg)] for each second in the air, and the winds found."""
    p = every_second(read(path))
    x, y, z = (smooth([q[j] for q in p], 1.0) for j in range(3))
    v = [(x[i + 1] - x[i], y[i + 1] - y[i]) for i in range(len(x) - 1)]
    fast = [i for i, q in enumerate(v) if math.hypot(*q) > 17]
    if len(fast) < 600:
        return [], []
    v, z = v[fast[0]:fast[-1]], z[fast[0]:fast[-1] + 1]
    turn, winds, i = turned(v), [], 0
    while i + 60 < len(turn):  # one minute of circling in one direction
        if abs(sum(turn[i:i + 60])) > 2.5 * 2 * math.pi:
            winds.append((i + 30, *circle(v[i:i + 60])))
            i += 60
        else:
            i += 10
    winds = winds or [(0, 0.0, 0.0)]
    air, k = [], 0
    for i, q in enumerate(v):
        while k + 1 < len(winds) and winds[k + 1][0] <= i:
            k += 1
        air.append((q[0] - winds[k][1], q[1] - winds[k][2]))
    speed = smooth([min(80.0, max(15.0, math.hypot(*q))) for q in air], 2.0)
    turn = smooth([max(-0.7, min(0.7, w)) for w in turned(air)], 1.0)
    climb = smooth([z[i + 1] - z[i] for i in range(len(turn))], 3.0)
    return [(s, max(-60.0, min(60.0, math.degrees(math.atan(s * w / G)))),
             max(-12.0, min(12.0, math.degrees(math.asin(max(-0.5, min(0.5, c / s)))))))
            for s, w, c in zip(speed, turn, climb, strict=False)], winds


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("files", nargs="+")
    p.add_argument("--engine", default="eskf")
    p.add_argument("--seeds", type=int, default=4)
    p.add_argument("--first", type=int, default=1)
    a = p.parse_args()
    out = run.SIM / "out/igc"
    exe = out / f"judge_{a.engine}.exe"
    if not run.build(exe, [a.engine]):
        sys.exit("build failed")
    logs = []
    for i, path in enumerate(a.files):
        rows, winds = flown(path)
        if not rows:
            print(f"{path}: too short")
            continue
        log = out / f"{i}.txt"
        log.write_text("".join("{:.2f} {:.2f} {:.2f}\n".format(*r) for r in rows), encoding="ascii")
        speeds, banks, few = sorted(r[0] * 3.6 for r in rows), [abs(r[1]) for r in rows], len(rows) // 50
        wind = sorted(math.hypot(*w[1:]) * 3.6 for w in winds)
        print(f"flight {i}: {len(rows) / 3600:.1f} h, {speeds[few]:.0f} to {speeds[-few]:.0f} "
              f"km/h, turning {100 * sum(b > 15 for b in banks) / len(banks):.0f} % of the time with "
              f"{sum(b for b in banks if b > 15) / max(1, sum(b > 15 for b in banks)):.0f}° of bank, "
              f"wind {wind[len(wind) // 2]:.0f} km/h")
        logs.append(log)

    def fly(job):
        log, (scenario, gps, _), seed = job
        text = subprocess.run([exe, "--phases", "--scenario", scenario, "--engine", a.engine, "--gps", str(gps),
                               "--seed", str(seed)], capture_output=True, text=True, check=True,
                              env={**os.environ, "AHS_LOG": str(log)}).stdout
        return list(csv.DictReader(text.splitlines(), FIELDS))

    jobs = [(log, f, a.first + i) for log in logs for f in FLIGHTS for i in range(a.seeds)]
    with ThreadPoolExecutor(max(1, (os.cpu_count() or 4) - 2)) as pool:
        done = list(pool.map(fly, jobs))
    print(HEAD)
    hazard = 0.0
    for flight in FLIGHTS:
        for i, log in enumerate(logs):
            rows = [r for j, d in zip(jobs, done, strict=True) if j[:2] == (log, flight) for r in d]
            hazard += sum(float(r["hazard"]) + float(r["heading_hazard"]) for r in rows)
            print(line(f"flight {i}", rows), "", flight[2])
    sys.exit(f"FAILED: wrong attitude or heading shown without a warning for {hazard:.1f} s" if hazard else 0)


if __name__ == "__main__":
    main()

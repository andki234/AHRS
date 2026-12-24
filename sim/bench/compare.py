# SPDX-License-Identifier: GPL-3.0-or-later
"""Every engine and the ideal filter on the same flights, on seeds nobody tuned on.

  Usage: .venv/Scripts/python sim/bench/compare.py [--first 6001] [--count 12] [--only-table]

Needs sim/out/bench/judge.exe from "sim/run.py --bench". Results: sim/out/bench/compare/{engines,ideal}.csv.
"""
import argparse
import collections
import concurrent.futures
import csv
import math
import pathlib
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import hostcc  # noqa: E402  the path is set above

OUT = hostcc.ROOT / "sim/out/bench"
DIR = OUT / "compare"
SCENARIOS = ("rest taxi cruise turn steep climb turb slip mixed drop_str drop_turn hand airstart "
             "bad_none bad_nan bad_stuck bad_spike bad_gap bad_gps bad_mag").split()


def rms(v):
    return math.sqrt(sum(x * x for x in v) / len(v))


def run(first, count):
    DIR.mkdir(parents=True, exist_ok=True)
    ideal = OUT / "ideal.exe"
    if hostcc.build(ideal, [str(HERE / "ideal.c")]):
        sys.exit("build failed")
    seeds = range(first, first + count)
    names = subprocess.run([str(OUT / "judge.exe"), "--list"], capture_output=True, text=True,
                           check=True).stdout
    scen = [s for s in SCENARIOS if s in names]

    def engine(job):
        sc, seed = job
        d = DIR / f"{sc}_{seed}"
        d.mkdir(exist_ok=True)
        subprocess.run([str(OUT / "judge.exe"), "--scenario", sc, "--seed", str(seed), "--jobs", "1", "--out", str(d)],
                       capture_output=True, check=True)
        with open(d / "results.csv") as f:
            rows = list(csv.DictReader(f))
        for f in d.iterdir():
            f.unlink()
        d.rmdir()
        return rows

    def bound(job):
        sc, seed, gps, model = job
        return subprocess.run([str(ideal), "--scenario", sc, "--seed", str(seed), "--gps", str(gps),
                               "--model", str(model)], capture_output=True, text=True, check=True).stdout

    with concurrent.futures.ThreadPoolExecutor(8) as pool:
        flights = [(c, s, g, m) for c in scen for s in seeds for g in (1, 0) for m in (0, 1, 2)]
        text = "".join(pool.map(bound, flights))
        (DIR / "ideal.csv").write_text(text)
        rows = [r for part in pool.map(engine, [(c, s) for c in scen for s in seeds]) for r in part]
    with open(DIR / "engines.csv", "w", newline="") as f:
        w = csv.DictWriter(f, rows[0].keys())
        w.writeheader()
        w.writerows(rows)


def table():
    ideal = collections.defaultdict(list)
    drops = collections.defaultdict(list)
    for line in open(DIR / "ideal.csv"):
        c = line.strip().split(",")
        if c[4] == "-1":
            continue
        ideal[c[0], c[2], f"ideal{c[3]}"].append([float(x) for x in c[4:8]])
        for d in c[8:] if c[2] == "1" else ():
            n, e, sig = d.split(":")
            drops[c[0], f"ideal{c[3]}", int(n)].append(float(e))
    rows = list(csv.DictReader(open(DIR / "engines.csv")))
    engines = list(dict.fromkeys(r["engine"] for r in rows))
    scen = list(dict.fromkeys(r["scenario"] for r in rows))
    for cal in ("all seeds", "calibrated compass only"):
        for gps in ("1", "0"):
            print(f"\n{'With' if gps == '1' else 'Without'} GPS, {cal}: tilt rms / worst, deg")
            print(f"{'':11}" + " ".join(f"{s[:9]:>10}" for s in scen) +
                  f" {'no bad_':>10}   p95 hazard s/flight shown%")
            for e in engines:
                line, every = "", []
                for s in (*scen, None):
                    sel = [r for r in rows if r["engine"] == e and r["gps"] == gps
                           and (s == r["scenario"] or (s is None and not r["scenario"].startswith("bad_")))
                           and (cal == "all seeds" or not int(r["seed"]) & 2)]
                    ok = [r for r in sel if float(r["tilt_rms"]) >= 0]
                    if s is None:
                        every = sel
                    line += (f" {rms([float(r['tilt_rms']) for r in ok]):5.2f}/"
                             f"{max(float(r['tilt_max']) for r in ok):4.0f}" if ok else f" {'-':>10}")
                ok = [float(r["tilt_p95"]) for r in every if float(r["tilt_rms"]) >= 0]
                print(f"{e:11}{line} {sum(ok) / len(ok) if ok else -1:5.2f}"
                      f" {sum(float(r['hazard_s']) for r in every) / max(1, len(every)):6.1f}"
                      f" {100 * sum(float(r['avail']) for r in every) / max(1, len(every)):6.1f}")
            if cal == "all seeds":
                for m in ("ideal0", "ideal1", "ideal2"):
                    for k, name in ((0, "bound"), (1, "run")):
                        v = {s: [x[k] for x in ideal[s, gps, m]] for s in scen}
                        line = "".join(f" {rms(v[s]):10.2f}" if v[s] else f" {'-':>10}" for s in scen)
                        every = [x for s in scen for x in v[s]]
                        print(f"{m} {name:5}{line} {rms(every):10.2f}")
    print("\nHorizontal error at the end of a GPS dropout, m: median / worst (number of dropouts), marked valid or not")
    for s in ("drop_str", "drop_turn", "mixed"):
        for e in engines:
            line = ""
            for n in (10, 30, 60):
                v = sorted(float(r[f"drop{n}_m"]) for r in rows
                           if r["engine"] == e and r["scenario"] == s and r["gps"] == "1"
                           and float(r[f"drop{n}_m"]) >= 0)
                line += f" {n:3}s {v[len(v) // 2]:7.1f}/{v[-1]:7.1f} ({len(v)})" if v else f" {n:3}s {'-':>19}"
            print(f"{s:14}{e:11}{line}")
        for m in ("ideal0", "ideal1", "ideal2"):
            line = ""
            for n in (10, 30, 60):
                v = sorted(drops[s, m, n])
                line += f" {n:3}s {v[len(v) // 2]:7.1f}/{v[-1]:7.1f} ({len(v)})" if v else f" {n:3}s {'-':>19}"
            print(f"{s:14}{m:11}{line}")


if __name__ == "__main__":
    p = argparse.ArgumentParser()
    p.add_argument("--first", type=int, default=6001)
    p.add_argument("--count", type=int, default=12)
    p.add_argument("--only-table", action="store_true")
    a = p.parse_args()
    if not a.only_table:
        run(a.first, a.count)
    table()

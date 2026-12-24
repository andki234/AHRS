# SPDX-License-Identifier: GPL-3.0-or-later
"""The heading on the screen in the flights of phases.py: the real display/state.py, fed with what the board would send.
Usage: .venv/Scripts/python sim/display_heading.py [--seeds 8] [--first 1]
Only flights with a calibrated compass. Fails if a heading that is over 15 degrees wrong is shown as proved."""
import argparse
import subprocess
import sys
from collections import defaultdict, deque
from concurrent.futures import ProcessPoolExecutor

import run

sys.path.insert(0, str(run.hostcc.ROOT / "display"))
from ahrs_link import Att, Mag  # noqa: E402  the path is set above
from gps_sim import wrap180  # noqa: E402  the path is set above
from state import State  # noqa: E402  the path is set above

FLIGHTS = (("any_tow", 1), ("any_tow", 0), ("any_winch", 0), ("any_circle", 1), ("any_iron", 1), ("any_i_run", 1))
EXE = run.SIM / "out/display/judge.exe"
WRONG = 15.0


def fly(job):
    """{part of the flight: [largest error, s without heading, s wrong, s wrong and shown as proved, largest jump]}"""
    (scenario, gps), seed = job
    text = subprocess.run([EXE, "--display", "--scenario", scenario, "--engine", "eskf", "--gps", str(gps), "--seed",
                           str(seed)], capture_output=True, text=True, check=True).stdout
    state, out, before, recent = State(), defaultdict(lambda: [0.0] * 5), 0.0, deque()
    for row in text.splitlines():
        name, *v = row.split(",")
        t, mode, roll, pitch, yaw, sigma, valid, h_sigma, gyro_yaw, x, y, z, true = map(float, v)
        now, dt, before = 100.0 + t, t - before, t
        state.packet(Att(t, int(mode), roll, pitch, yaw, 0.0, 0.0, sigma, int(valid), h_sigma, gyro_yaw), now)
        state.packet(Mag(t, 1, x, y, z, 1, x, y, z), now)
        shown, part = state.view(now)[2], out[name]
        if shown is None:
            part[1] += dt
            recent.clear()
            continue
        error = wrap180(shown - true)
        recent.append((t, error))
        while t - recent[0][0] > 1.0:
            recent.popleft()
        part[4] = max(part[4], abs(wrap180(error - recent[0][1])))
        error = abs(error)
        part[0] = max(part[0], error)
        if error > WRONG:
            part[2] += dt
            part[3] += dt if state.heading_proved() and not state.alarms(now=now) else 0.0
    return dict(out)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--seeds", type=int, default=8)
    p.add_argument("--first", type=int, default=1)
    a = p.parse_args()
    if not run.build(EXE, ["eskf"]):
        sys.exit("build failed")
    seeds = [s for s in range(a.first, a.first + 2 * a.seeds + 4) if not s & 2][:a.seeds]
    jobs = [(f, s) for f in FLIGHTS for s in seeds]
    with ProcessPoolExecutor(12) as pool:
        done = list(pool.map(fly, jobs))
    names = list(done[0])
    names += [n for d in done for n in d if n not in names]
    total = 0.0
    print("Largest error of the heading on the screen, degrees\n" + " " * 18 +
          "".join(f"{s.removeprefix('any_') + ('' if g else ' -GPS'):>12}" for s, g in FLIGHTS) +
          "   > 15 deg, s   of it as proved, s   jump in 1 s")
    for name in dict.fromkeys(names):
        cells, wrong, jump = "", [0.0, 0.0], 0.0
        for f in FLIGHTS:
            parts = [d[name] for (g, _), d in zip(jobs, done, strict=True) if g == f and name in d]
            cells += f"{max(x[0] for x in parts):12.1f}" if parts else f"{'-':>12}"
            wrong = [w + sum(x[i] for x in parts) for w, i in zip(wrong, (2, 3), strict=True)]
            jump = max([jump, *(x[4] for x in parts)])
        total += wrong[1]
        print(f"{name:18}{cells}{wrong[0]:14.0f}{wrong[1]:21.1f}{jump:14.1f}")
    sys.exit(f"FAILED: a wrong heading was shown as proved for {total:.1f} s" if total else 0)


if __name__ == "__main__":
    main()

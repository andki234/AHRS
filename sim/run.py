# SPDX-License-Identifier: GPL-3.0-or-later
"""Build and run the AHRS judge with every engine that exists.
Usage: .venv/Scripts/python sim/run.py [--only ENGINE] [judge options, e.g. --quick, --final, --selftest]"""
import argparse
import os
import re
import subprocess
import sys

import hostcc

CORE = hostcc.ROOT / "components/nav_core"
SIM = hostcc.ROOT / "sim"


def sources(engines):
    """The simulator, shared nav_core files, and the files of the wanted engines only."""
    core = [p for p in sorted(CORE.glob("*.c"))
            if not p.stem.startswith("engine_") or p.stem.split("_")[1] in ("baseline", *engines)]
    return [str(p) for p in (SIM / "judge.c", SIM / "simflight.c", *core)]


def build(exe, engines, bench=()):
    return hostcc.build(exe, [*sources(engines), *(f"-DHAVE_{e.upper()}" for e in engines), *bench]) == 0


def in_use(exe):
    """Windows does not allow writing to a program that is running."""
    try:
        with open(exe, "r+b"):
            return False
    except FileNotFoundError:
        return False
    except PermissionError:
        return True


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--only", metavar="ENGINE", help="this engine and the baseline, in its own folder")
    p.add_argument("--bench", action="store_true", help="also the proven engines in sim/bench/, in the folder bench")
    args, rest = p.parse_known_args()

    found = [m[1] for f in sorted(CORE.glob("engine_*.c")) if (m := re.fullmatch(r"engine_([a-z0-9]+)", f.stem))]
    engines = [e for e in found if e != "baseline" and args.only in (None, e)]
    if args.only and args.only not in found:
        sys.exit(f"components/nav_core/engine_{args.only}.c does not exist")
    out = SIM / "out" / ("bench" if args.bench else args.only or "all")
    if in_use(out / "judge.exe"):
        out = out.with_name(f"{out.name}_{os.getpid()}")
        print(f"another run is active, using {out}", file=sys.stderr)
    exe = out / "judge.exe"
    left_out = 0
    if args.bench:
        import bench.build
        objects = bench.build.build()
        if not objects or not build(exe, engines, ["-DBENCH", *objects, "-lc++"]):
            sys.exit("build failed")
    elif not build(exe, engines):
        if args.only:
            sys.exit("build failed")
        good = [e for e in engines if build(out / f"try_{e}.exe", [e])]
        left_out = len(engines) - len(good)  # shown, and still a failure
        print(f"WARNING: left out because they do not build: {sorted(set(engines) - set(good))}", file=sys.stderr)
        if not build(exe, good):
            sys.exit("build failed")
    code = subprocess.run([str(exe), "--out", str(out), *rest], check=False).returncode
    sys.exit(code or left_out)


if __name__ == "__main__":
    main()

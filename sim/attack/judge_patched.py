# SPDX-License-Identifier: GPL-3.0-or-later
"""Run the normal judge with patched copies made by dbg.py.

Usage: python sim/attack/judge_patched.py NAME [judge options]"""
import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "sim"))
import hostcc  # noqa: E402  the path is set above

out = ROOT / "sim/out/attack" / sys.argv[1]
core = ROOT / "components/nav_core"
files = [ROOT / "sim/judge.c", ROOT / "sim/simflight.c", core / "att.c", core / "engine_baseline.c",
         out / "engine_eskf.c", out / "engine_robust.c"]
if hostcc.build(out / "judge.exe", [*map(str, files), "-DHAVE_ESKF", "-DHAVE_ROBUST"]):
    sys.exit("build failed")
sys.exit(subprocess.run([str(out / "judge.exe"), "--out", str(out), *sys.argv[2:]], check=False).returncode)

# SPDX-License-Identifier: GPL-3.0-or-later
"""Compile C sources into a Windows program with the Zig compiler in .venv.
Usage: .venv/Scripts/python sim/hostcc.py OUT.exe SOURCE.c [SOURCE.c ...] [-Dname=value ...]"""
import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent


def build(out, args):
    pathlib.Path(out).resolve().parent.mkdir(parents=True, exist_ok=True)
    return subprocess.run([sys.executable, "-m", "ziglang", "cc", "-target", "x86_64-windows-gnu", "-std=c17", "-O2",
                           "-Wall", "-Wextra", "-Werror", "-Wdouble-promotion", "-fno-sanitize=undefined",
                           "-I", str(ROOT / "components/nav_core/include"), "-I", str(ROOT / "sim"),
                           *args, "-o", str(out), "-lm"], check=False).returncode


if __name__ == "__main__":
    sys.exit(build(sys.argv[1], sys.argv[2:]))

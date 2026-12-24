# SPDX-License-Identifier: GPL-3.0-or-later
"""Check the C code with clang-tidy (.clang-tidy) and the Python code with ruff (ruff.toml).

Usage: .venv/Scripts/python tools/lint.py [--py | FILE.c FILE.py ...]
--py checks only the Python code. Exit code 1 if anything is found.
Uses the clang-tidy that ESP-IDF installs. Build the firmware first: its build says how each file is compiled."""
import json
import pathlib
import re
import shlex
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

ROOT = pathlib.Path(__file__).resolve().parent.parent
TOOLS = pathlib.Path("C:/Espressif/tools")
SKIP = ("sim/bench/third_party/", "sim/bench/shim_")  # other projects' code


def newest(pattern):
    found = sorted(TOOLS.glob(pattern))
    if not found:
        sys.exit(f"not installed: {TOOLS / pattern}")
    return found[-1]


def firmware_flags():
    """Defines and include folders per firmware file, from the ESP-IDF builds."""
    flags = {}
    for build in (ROOT / "test/target/build", ROOT / "build"):
        database = build / "compile_commands.json"
        if not database.exists():
            sys.exit(f"build first, missing: {database}")
        for entry in json.loads(database.read_text(encoding="utf-8")):
            args = shlex.split(entry["command"].replace("\\", "/").replace('/"', '\\"'))
            flags[pathlib.Path(entry["file"]).resolve()] = [a for a in args if re.match(r"-[DI]", a)]
    return flags


def sources():
    listed = subprocess.run(["git", "ls-files", "--cached", "--others", "--exclude-standard", "*.c"],
                            cwd=ROOT, capture_output=True, text=True, check=True).stdout.split("\n")
    return [ROOT / f for f in listed if f and not f.startswith(SKIP)]


def lint_python(files):
    """True if ruff finds something."""
    print("Python:", flush=True)
    return subprocess.run([sys.executable, "-m", "ruff", "check", "--no-cache", "--output-format", "concise",
                           *map(str, files or [ROOT])], cwd=ROOT, check=False).returncode != 0


def lint_c(files):
    """True if clang-tidy finds something."""
    tidy = newest("esp-clang/*/esp-clang/bin/clang-tidy.exe")
    gcc = newest("xtensa-esp-elf/*/xtensa-esp-elf/bin/xtensa-esp32s3-elf-gcc.exe")
    specs = ROOT / "build/specs/picolibc.specs"
    verbose = subprocess.run([gcc, f"-specs={specs.as_posix()}", "-E", "-v", "-xc", "-"], input="",
                             capture_output=True, text=True, check=True).stderr
    listing = verbose.split("search starts here:")[-1].split("End of search list")[0]
    system = [d.strip() for d in listing.splitlines() if d.strip() and "/lib/gcc/" not in d.replace("\\", "/")]
    common = ["--target=xtensa-esp32s3-elf", "-mcpu=esp32s3", "-std=gnu23", "-Wall", "-Wextra",
              *(a for d in system for a in ("-isystem", d))]
    firmware = firmware_flags()
    plain = [f"-I{ROOT / d}" for d in ("components/nav_core/include", "components/link/include",
                                       "components/calib/include", "components/gnss_ubx/include", "sim", "test/cases")]

    root = "/".join(re.escape(p) for p in ROOT.parts[1:]).replace("/", r"[/\\]")
    ours = root + r"[/\\](components|main|sim|test[/\\](cases|host|target[/\\]main))[/\\]"

    def check(path):
        r = subprocess.run([tidy, "--quiet", f"--header-filter={ours}", str(path), "--", *common,
                            *firmware.get(path.resolve(), plain)], cwd=ROOT, capture_output=True, text=True,
                           encoding="utf-8", errors="replace", check=False)
        return path, r.returncode, r.stdout.strip() or (r.stderr.strip() if r.returncode else "")

    failed = 0
    with ThreadPoolExecutor(4) as pool:
        for path, code, text in pool.map(check, files):
            failed += code != 0
            print(f"{'FAIL' if code else 'ok  '} {path.relative_to(ROOT).as_posix()}")
            if text:
                print(text)
    print(f"{len(files)} files, {failed} with findings")
    return failed != 0


def main():
    args = sys.argv[1:]
    named = [pathlib.Path(a).resolve() for a in args if a != "--py"]
    if bad := [str(f) for f in named if f.suffix not in (".c", ".py") or not f.is_file()]:
        sys.exit(f"not a C or Python file: {', '.join(bad)}")
    python, c = ([f for f in named if f.suffix == s] for s in (".py", ".c"))
    found = False
    if python or not named:
        found = lint_python(python)
    if c or not args:
        found = lint_c(c or sources()) or found
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())

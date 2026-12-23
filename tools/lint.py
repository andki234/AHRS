# SPDX-License-Identifier: GPL-3.0-or-later
"""Check the project's C code with clang-tidy (rules in .clang-tidy). Exit code 1 if anything is found.

Usage: .venv/Scripts/python tools/lint.py [FILE.c ...]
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
SKIP = ("sim/bench/",)  # other projects' code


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


def main():
    tidy = newest("esp-clang/*/esp-clang/bin/clang-tidy.exe")
    gcc = newest("xtensa-esp-elf/*/xtensa-esp-elf/bin/xtensa-esp32s3-elf-gcc.exe")
    specs = ROOT / "build/specs/picolibc.specs"
    verbose = subprocess.run([gcc, f"-specs={specs.as_posix()}", "-E", "-v", "-xc", "-"], input="",
                             capture_output=True, text=True).stderr
    listing = verbose.split("search starts here:")[-1].split("End of search list")[0]
    system = [d.strip() for d in listing.splitlines() if d.strip() and "/lib/gcc/" not in d.replace("\\", "/")]
    common = ["--target=xtensa-esp32s3-elf", "-mcpu=esp32s3", "-std=gnu23", "-Wall", "-Wextra",
              *(a for d in system for a in ("-isystem", d))]
    firmware = firmware_flags()
    plain = [f"-I{ROOT / 'components/nav_core/include'}", f"-I{ROOT / 'sim'}"]

    ours = "/".join(re.escape(p) for p in ROOT.parts[1:]).replace("/", r"[/\\]") + r"[/\\](components|main|sim|test)[/\\]"

    def check(path):
        r = subprocess.run([tidy, "--quiet", f"--header-filter={ours}", str(path), "--", *common, *firmware.get(path.resolve(), plain)],
                           cwd=ROOT, capture_output=True, text=True, encoding="utf-8", errors="replace")
        return path, r.returncode, r.stdout.strip() or (r.stderr.strip() if r.returncode else "")

    files = [pathlib.Path(a).resolve() for a in sys.argv[1:]] or sources()
    failed = 0
    with ThreadPoolExecutor(4) as pool:
        for path, code, text in pool.map(check, files):
            failed += code != 0
            print(f"{'FAIL' if code else 'ok  '} {path.relative_to(ROOT).as_posix()}")
            if text:
                print(text)
    print(f"{len(files)} files, {failed} with findings")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())

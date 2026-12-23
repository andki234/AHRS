# SPDX-License-Identifier: GPL-3.0-or-later
"""Build, flash and run the on-target tests. Usage (IDF environment): python run.py COM12
Replaces the AHRS firmware; flash the main project again afterwards."""
import pathlib
import subprocess
import sys
import time

import serial

here = pathlib.Path(__file__).parent
port = sys.argv[1]
idf = [sys.executable, str(pathlib.Path(__import__("os").environ["IDF_PATH"]) / "tools" / "idf.py")]
subprocess.run(idf + ["-p", port, "build", "flash"], cwd=here, check=True)
end = time.time() + 30
while time.time() < end:
    try:
        with serial.Serial(port, timeout=1) as s:
            while time.time() < end:
                line = s.readline().decode(errors="replace").strip()
                if line:
                    print(line)
                if line.startswith("TESTS_DONE"):
                    sys.exit(0 if " PASS " in line else 1)
    except serial.SerialException:
        time.sleep(0.3)
sys.exit("no result from the board")

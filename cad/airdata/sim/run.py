# SPDX-License-Identifier: GPL-3.0-or-later
"""Simulate the supply and the I2C lines of the air data board in LTspice and compare with the limits of the parts.

Run: python cad/airdata/sim/run.py   (needs LTspice; set LTSPICE if it is installed elsewhere)

rev 1 is board rev B, without the damping and the extra capacitors.
rev 2 is the present board, rev A.01 (same circuit as rev C).
Open a .cir file in LTspice to see the curves. The models are simple: read the assumptions in each file.
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
LTSPICE = os.environ.get("LTSPICE", str(Path.home() / "AppData/Local/Programs/ADI/LTspice/LTspice.exe"))
OLD, NEW = 0, 1  # order of the steps; in i2c.cir the steps are 1.5k, 2.2k and 4.7k
# file, measurement, unit, factor, step before, step now, test, limit
CHECKS = (
    ("hotplug", "v5f_peak", "V", 1, OLD, NEW, "below", 6.0),
    ("hotplug", "v33_end", "V", 1, OLD, NEW, "above", 3.23),
    ("hotplug", "r13_peak_w", "W", 1, OLD, NEW, None, None),
    ("ripple", "sensor_100", "dB", 1, OLD, NEW, "below", -80),
    ("ripple", "sensor_1k", "dB", 1, OLD, NEW, "below", -80),
    ("ripple", "sensor_10k", "dB", 1, OLD, NEW, "below", -80),
    ("ripple", "sensor_100k", "dB", 1, OLD, NEW, "below", -80),
    ("sensor", "ramp", "us", 1e6, OLD, NEW, "above", 10),
    ("sensor", "dip", "mV", 1e3, OLD, NEW, None, None),
    ("i2c", "bus_rise", "ns", 1e9, 2, 1, "below", 300),
    ("i2c", "channel_rise", "ns", 1e9, 2, 1, "below", 300),
    ("i2c", "sink_ma", "mA", 1, 2, 1, "below", 3),
)


def simulate(folder, name):
    """Return {measurement: [value of each step]}."""
    circuit = shutil.copy(HERE / f"{name}.cir", folder)
    subprocess.run([LTSPICE, "-b", circuit], check=True, timeout=60)
    raw = Path(folder, f"{name}.log").read_bytes()
    log = raw.decode("utf-16-le" if b"\0" in raw[:4] else "utf-8", errors="replace")
    values = {}
    for part in log.split("Measurement: ")[1:]:
        lines = part.splitlines()
        found = [re.match(r"\s*\d+\s+\(?([-+\d.e]+)", line) for line in lines[2:]]
        values[lines[0].strip()] = [float(m.group(1)) for m in found if m]
    return values


def main():
    with tempfile.TemporaryDirectory() as folder:
        results = {name: simulate(folder, name) for name in dict.fromkeys(check[0] for check in CHECKS)}
    failed = 0
    print(f"{'':25}{'rev B':>9}{'A.01':>9}")
    for name, key, unit, factor, before, now, test, limit in CHECKS:
        old, new = (results[name][key][i] * factor for i in (before, now))
        ok = test is None or (new < limit if test == "below" else new > limit)
        failed += not ok
        note = "" if test is None else f"{test} {limit}: {'ok' if ok else 'FAILED'}"
        print(f"{name + ' ' + key:25}{old:9.2f}{new:9.2f} {unit:3} {note}")
    sys.exit(f"{failed} limits broken" if failed else 0)


if __name__ == "__main__":
    main()

# SPDX-License-Identifier: GPL-3.0-or-later
"""Print sensor status for a few seconds. Close the live window first. Usage: python display/status.py [COM12]"""
import collections
import sys
import time

from ahrs_link import ACC_G, GYRO_DPS, Reader, heading

count, last = collections.Counter(), {}


def packet(p):
    k = type(p).__name__
    count[k] += 1
    last[k] = p
    if k == "Health":
        print(f"t={p.t:.0f} imu_ok={p.imu_ok} who=0x{p.who:02x} found={[hex(a) for a in p[3:7]]} samples={p.samples} "
              f"rate={p.rate_hz:.1f} T={p.temp_c:.1f} i2c_err={p.i2c_errors} overruns={p.overruns} "
              f"pair_err={p.pair_errors}")


r = Reader(sys.argv[1] if len(sys.argv) > 1 else None, packet)
r.start()
time.sleep(6)
r.running = False
print(r.status, dict(count), "bad", r.decoder.bad, "lost", r.decoder.lost)
print(last.get("Att"))
print(last.get("Calib"))
if "Raw" in last:
    s = last["Raw"].samples[-1]
    acc = [v * ACC_G for v in s[3:]]
    print("gyro dps", [round(v * GYRO_DPS, 2) for v in s[:3]], "accel g", [round(v, 3) for v in acc])
    if "Mag" in last and last["Mag"].ok:
        print("mag gauss", [round(v, 3) for v in last["Mag"][6:]], "heading", heading(acc, last["Mag"][6:]))

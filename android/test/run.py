# SPDX-License-Identifier: GPL-3.0-or-later
"""The calculations of the Android app against the Python display, on the same made-up and partly broken data.
Usage: .venv/Scripts/python android/test/run.py [number of flights]
Uses the Kotlin compiler and the Java that come with Android Studio."""
import collections
import math
import os
import pathlib
import random
import struct
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "display"))
import ahrs_link as link  # noqa: E402  the path is set above
from gps_nav import airspeed_text, wind_text  # noqa: E402  the path is set above
from gps_sim import wrap180  # noqa: E402  the path is set above
from heading_gyro import HeadingGyro  # noqa: E402  the path is set above
from state import State  # noqa: E402  the path is set above

STUDIO = pathlib.Path(os.environ.get("ANDROID_STUDIO", "C:/Program Files/Android/Android Studio"))
OUT = ROOT / "android/build/test"
DATA, LEVEL, LEVEL_CLEAR, SYNC, SYNC_CLEAR, FREE, ALIGN, TURN = range(8)
STEP_S = 0.02


class Board:
    """Sends what the board would send in a flight with faults."""

    def __init__(self, rng):
        self.rng, self.seq, self.t = rng, 0, rng.uniform(0, 100)
        self.roll = self.pitch = 0.0
        self.yaw, self.drift, self.turn = rng.uniform(0, 360), rng.uniform(-180, 180), 0.0
        self.mode, self.until = 0, self.t + 1
        self.counts = [0] * 6  # overruns, I2C, pair, saturated, gaps, restarts
        self.iron = 0.0
        self.fault = ""

    def frame(self, kind, body, version=link.VERSION):
        self.seq = (self.seq + 1) & 0xFFFF
        p = link.HEADER.pack(version, kind, self.seq, int(self.t * 1e6)) + body
        p += link.crc16(p).to_bytes(2, "little")
        blocks = p.split(b"\0")
        return b"".join(bytes([len(b) + 1]) + b for b in blocks) + b"\0"

    def field(self):
        """North and down, with iron that turns with the aircraft, in sensor axes."""
        r, p, y = (math.radians(a) for a in (self.roll, self.pitch, self.yaw))
        n, d = 0.16, 0.48
        if self.fault == "steep":  # near the limit for a heading
            n, d = 0.08 + self.rng.gauss(0, 0.004), 0.21
        x = math.cos(p) * math.cos(y) * n - math.sin(p) * d
        yy = (math.sin(r) * math.sin(p) * math.cos(y) - math.cos(r) * math.sin(y)) * n + math.sin(r) * math.cos(p) * d
        z = (math.cos(r) * math.sin(p) * math.cos(y) + math.sin(r) * math.sin(y)) * n + math.cos(r) * math.cos(p) * d
        return yy, x + self.iron, -z

    def step(self):
        rng = self.rng
        self.t += STEP_S
        if self.t > self.until:
            self.until = self.t + rng.uniform(1, 12)
            self.fault = rng.choice(["", "", "", "iron", "steep", "fast", "vibration", "doubt", "no mag", "heading",
                                     "count", "noise", "version", "nan", "restart", "gap", "silent", "still", "still",
                                     "no gps"])
            self.turn = rng.choice([0, 0, 3, -3, 12, 25])
            self.mode = 0 if self.fault == "restart" else rng.choice([1, 1, 1, 3, 4] + [2] * (rng.random() < 0.2))
            self.iron = 0.08 if self.fault == "iron" else 0.0
            if self.fault == "restart":
                self.t, self.until, self.drift = 0.0, 2.0, rng.uniform(-180, 180)
            elif self.fault == "gap":
                self.t += rng.uniform(0.5, 3)
            elif self.fault == "count":
                self.counts[rng.randrange(6)] += 1
        still = self.fault == "still"
        turn = 0.0 if still else self.turn
        self.yaw = (self.yaw + turn * STEP_S) % 360
        if not still:
            self.roll = max(-80, min(80, self.roll + rng.gauss(0, 0.5) + (turn - self.roll) * 0.02))
            self.pitch = max(-60, min(60, self.pitch + rng.gauss(0, 0.3) - self.pitch * 0.02))
        if self.fault == "silent":
            return b""
        gyro_yaw = (self.yaw + self.drift) % 360
        yaw = (self.yaw + (40 if self.fault == "heading" else rng.gauss(0, 1))) % 360
        roll = math.nan if self.fault == "nan" and rng.random() < 0.3 else self.roll
        out = self.frame(link.ATT, link._ATT.pack(
            self.mode, roll, self.pitch, yaw, turn, rng.gauss(0, 0.05), 6 if self.fault == "doubt" else 1,
            self.fault != "heading" and self.t % 60 > 8, 2, gyro_yaw), 5 if self.fault == "version" else link.VERSION)
        rate = 26000 if self.fault == "fast" else 300
        samples = [[int(rng.gauss(0, rate)) for _ in range(6)] for _ in range(8)]
        out += self.frame(link.RAW, link._RAW.pack(0, 8) + b"".join(
            link._SAMPLE.pack(*(max(-32768, min(32767, v)) for v in s)) for s in samples))
        if self.fault != "no mag":
            m = self.field()
            out += self.frame(link.MAG, link._MAG.pack(1, *m, int(self.t % 100 > 5), *m))
        if rng.random() < 0.2 and self.fault != "no gps":
            v = 1.0 if self.fault == "still" else 40.0
            lat, lon = int(rng.uniform(-91e7, 91e7)), int(rng.uniform(-181e7, 181e7))
            out += self.frame(link.NAV, link._NAV.pack(
                rng.random() < 0.95, lat, lon, rng.uniform(-50, 4000), rng.gauss(0, v), rng.gauss(0, v), 0, 3,
                rng.random() < 0.8, rng.gauss(0, 5), rng.gauss(0, 5), rng.uniform(5, 80)))
            out += self.frame(link.GNSS, link._GNSS.pack(
                rng.random() < 0.95, 3, 1, rng.randrange(30), 1, 0, 0, *[0.0] * 8))
        if rng.random() < 0.05:
            a, b, c, d, e, f = self.counts
            out += self.frame(link.HEALTH, link._HEALTH.pack(
                1, 0x6C, 0x6A, 0, 0, 0, 1, a, b, c, d, 0, 417, math.nan, 0, 0, 0, 300, 90, e, 0, f,
                0.5 if self.fault == "vibration" else 0.05))
        if self.fault == "noise":
            broken = bytearray(out)
            for _ in range(rng.randrange(3)):
                broken[rng.randrange(len(broken))] = rng.randrange(256)
            out = bytes(broken[:rng.randrange(1, len(broken) + 1)])
        return out


def flight(seed, seconds=240):
    """[(operation, time, value, bytes)]"""
    rng = random.Random(seed)
    board, now, steps, held = Board(rng), rng.uniform(0, 1000), [], b""
    late = 0
    for _ in range(int(seconds / STEP_S)):
        now += STEP_S
        held += board.step()
        late = late - 1 if late else (rng.randrange(5, 40) if rng.random() < 0.002 else 0)
        if not late:  # otherwise the data waits somewhere on the way
            cut = rng.randrange(len(held) + 1) if rng.random() < 0.3 else len(held)
            steps.append((DATA, now + rng.uniform(0, 0.005), 0.0, held[:cut]))
            held = held[cut:]
        else:
            steps.append((DATA, now, 0.0, b""))
        if rng.random() < 0.02:
            op = rng.choice([LEVEL, LEVEL, LEVEL_CLEAR, SYNC, SYNC_CLEAR, FREE, ALIGN, TURN])
            steps.append((op, now + 0.006, rng.uniform(-180, 360), b""))
    return steps


def expected(steps):
    """What the Python display shows after each step."""
    state, decoder, gyro = State(), link.Decoder(), HeadingGyro()

    def inputs(now):
        _, att, hdg, *_ = state.view(now)
        return att.gyro_yaw if att else None, state.epoch, hdg

    for op, now, value, data in steps:
        note = ""
        if op == DATA:
            for p in decoder.feed(data):
                state.packet(p, now)
        elif op == LEVEL:
            note = state.set_level(now) or ""
        elif op == LEVEL_CLEAR:
            state.clear_level()
        elif op in (SYNC, SYNC_CLEAR):
            compass = state.compass(now)
            if op == SYNC_CLEAR or compass is not None:
                state.heading_sync = 0.0 if op == SYNC_CLEAR else wrap180(value - compass)
                if gyro.free:
                    gyro.align(*inputs(now))
        elif op == FREE:
            gyro.toggle(*inputs(now))
        elif op == ALIGN:
            gyro.align(*inputs(now))
        elif op == TURN:
            gyro.turn(value)
        status, att, hdg, speed, alt = state.view(now)
        numbers = (att.roll, att.pitch, att.slip, hdg, gyro.heading(*inputs(now)), att.yaw) if att else (None,) * 6
        nav = state.navigation() if status != "NO DATA" else None
        numbers += (speed, alt, *((nav.track, nav.lat, nav.lon, nav.sigma, nav.tas_kt, nav.wind_kt, nav.wind_from)
                                  if nav else (None,) * 7), state.satellites())
        yield (status.replace(" ", "_"), numbers, "+".join(state.alarms(decoder.lost + decoder.bad, now)),
               str(state.heading_proved()).lower(), str(state.mag_calibrated).lower(), str(state.epoch),
               str(decoder.bad), str(decoder.lost),
               "-" if decoder.other_version is None else str(decoder.other_version), note,
               wind_text(nav) if nav else "-", airspeed_text(nav) if nav else "-")


def same(want, line):
    status, numbers, *rest = line.split("|")
    if (want[0], *want[2:]) != (status, *rest):
        return False
    for a, b in zip(want[1], numbers.split(","), strict=True):
        if (a is None) != (b == "-") or (a is not None and min(abs(a - float(b)), abs(wrap180(a - float(b)))) > 1e-4):
            return False
    return True


def build():
    java = STUDIO / "jbr"
    jar = OUT / "replay.jar"
    OUT.mkdir(parents=True, exist_ok=True)
    sources = [*(ROOT / "android/app/src/main/java/org/ahs/display/core").glob("*.kt"),
               ROOT / "android/test/Replay.kt"]
    if not jar.exists() or jar.stat().st_mtime < max(s.stat().st_mtime for s in sources):
        compiler = STUDIO / "plugins/Kotlin/kotlinc/lib/kotlin-compiler.jar"
        subprocess.run([java / "bin/java.exe", "-cp", compiler, "org.jetbrains.kotlin.cli.jvm.K2JVMCompiler",
                        "-Werror", "-include-runtime", "-d", jar, *sources], check=True)
    return [java / "bin/java.exe", "-cp", jar, "org.ahs.display.core.ReplayKt"]


def main():
    flights = int(sys.argv[1]) if len(sys.argv) > 1 else 6
    replay, seen, total = build(), collections.Counter(), 0
    for seed in range(flights):
        steps = flight(seed)
        script, answer = OUT / "script.bin", OUT / "answer.txt"
        script.write_bytes(b"".join(struct.pack(">bddi", op, now, value, len(data)) + data
                                    for op, now, value, data in steps))
        subprocess.run([*replay, script, answer], check=True)
        lines = answer.read_text(encoding="utf-8").splitlines()
        for i, (want, line) in enumerate(zip(expected(steps), lines, strict=True)):
            if not same(want, line):
                sys.exit(f"FAILED: flight {seed}, step {i} {steps[i][:3]}\nPython {want}\nKotlin {line}")
            seen.update([want[0], *(want[2].split("+") if want[2] else ()), want[9] or "-"])
            seen["heading shown"] += want[1][3] is not None
            seen["free gyro shown"] += want[1][4] not in (None, want[1][3])
            seen["position shown"] += want[1][9] is not None
            seen["standing"] += want[1][9] is not None and want[1][8] is None
            seen["no position"] += want[1][0] is not None and want[1][9] is None
            seen["heading proved"] += want[3] == "true"
        total += len(lines)
    # A situation that never came up has not been compared
    for name in ("OK", "ALIGN", "FAIL", "NO_DATA", "COMPASS LOST", "COMPASS DISTURBED", "HORIZON UNCERTAIN",
                 "HIGH VIBRATION", "HEADING UNCERTAIN", "SENSOR OVERLOAD", "SENSOR DATA LOST", "SENSOR RESTARTED",
                 "LINK DATA LOST", "ROLL TOO FAST", "LEVEL: HOLD STILL", "LEVEL: NO ATTITUDE",
                 "LEVEL: HORIZON UNCERTAIN", "heading shown", "free gyro shown", "heading proved",
                 "position shown", "standing", "no position"):
        if not seen[name]:
            sys.exit(f"FAILED: the flights never showed {name}: {dict(seen)}")
    print(f"{flights} flights, {total} steps: the app and the Python display agree")
    print(dict(seen))


if __name__ == "__main__":
    main()

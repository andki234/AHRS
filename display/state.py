# SPDX-License-Identifier: GPL-3.0-or-later
"""What the display knows: latest values, heading and alarms. No drawing, so it can be tested by itself."""
import math
import threading
import time
from collections import deque

from ahrs_link import GYRO_DPS, Att, Gnss, Health, Mag, Nav, Raw, heading
from compass_check import CompassCheck
from gps_nav import GpsNav
from gps_sim import GpsSim, wrap180

STALE_S = 0.2
ALIGN, RUNNING = 0, 1
VALID = (RUNNING, 3, 4)  # without GPS, with GPS, GPS just lost
ALARM_S = 10  # how long a passing fault stays on the screen
MAX_VIBRATION_G = 0.3  # RMS per axis; in the simulator 0.25 is harmless, at 0.5 the horizon can go wrong unnoticed
MAX_DOUBT_DEG = 4.0  # the filter's own 1-sigma; it hides the horizon at 8
MAX_HEADING_ERROR = 15.0  # degrees between the heading shown and the filter's own; its limit for a valid heading
COMPASS_S = 2.0  # smoothing of the compass, for checking it
FOLLOW_S = 20.0  # the heading shown is carried by the gyro and follows the compass this slowly
DISTURBED_DEG = 10.0  # compass this far from the heading shown: something magnetic came or went, or the gyro drifts
HOLD_S = 60.0  # so long the gyro is believed instead
TURN_DEG = 12.0  # turning this much costs the gyro as much of its accuracy as a second does
GAP_S = 1.5  # board time without attitudes; it may have started again meanwhile
MAX_LEVEL_TURN = 1.0  # deg/s; a steady turn is not level
LEVEL_MAX = 15.0  # degrees; more is a mounting error, not something to correct here
GYRO_RANGE = 495.0  # deg/s about each axis; the filter on the board refuses more
MAX_RATE = 400.0  # deg/s; warn before the gyro reaches its range
FAST_SAMPLES = 4  # in a row, 10 ms; a knock is shorter
AXES = ("PITCH", "ROLL", "YAW")  # sensor axes X right, Y forward, Z up
NAV_STALE_S = 0.5  # board time; it comes ten times a second
INS = 3
LATE_CREEP = 1e-4  # the clocks of the board and the PC differ by less than this
# Most important first: only the first ones are named when there are many
PRIORITY = ("HORIZON UNCERTAIN", "SENSOR OVERLOAD", "HIGH VIBRATION", "HEADING UNCERTAIN", "COMPASS DISTURBED",
            "COMPASS LOST")


def importance(alarm):
    return PRIORITY.index(alarm) if alarm in PRIORITY else len(PRIORITY)


def level_attitude(att, level):
    """Attitude of the aircraft when the sensor shows `level` = (roll, pitch) with the aircraft level."""
    if level == (0.0, 0.0):
        return att
    r, p, r0, p0 = (math.radians(x) for x in (att.roll, att.pitch, *level))
    down = (-math.sin(p), math.cos(p) * math.sin(r), math.cos(p) * math.cos(r))  # seen from the sensor
    # The nose of the aircraft does not point where the sensor does, except when level
    ahead = (math.cos(p0), math.sin(p0) * math.sin(r0), math.sin(p0) * math.cos(r0))  # the nose, seen from the sensor
    turn = math.degrees(math.atan2(math.cos(r) * ahead[1] - math.sin(r) * ahead[2], math.cos(p) * ahead[0] +
                                   math.sin(p) * (math.sin(r) * ahead[1] + math.cos(r) * ahead[2])))
    x = math.cos(p0) * down[0] + math.sin(p0) * (math.sin(r0) * down[1] + math.cos(r0) * down[2])
    y = math.cos(r0) * down[1] - math.sin(r0) * down[2]
    z = -math.sin(p0) * down[0] + math.cos(p0) * (math.sin(r0) * down[1] + math.cos(r0) * down[2])
    return att._replace(roll=math.degrees(math.atan2(y, z)), pitch=math.degrees(-math.asin(max(-1.0, min(1.0, x)))),
                        yaw=(att.yaw + turn) % 360, gyro_yaw=(att.gyro_yaw + turn) % 360,
                        slip=att.slip - math.sin(r0) * math.cos(p0))


class State:
    """Latest values. Everything is None or invalid until real data has arrived."""

    def __init__(self):
        self.lock = threading.Lock()
        self.att = self.health = None
        self.att_time = self.mag_time = -1e9
        self.mag_heard = -1e9  # the compass answered, even if its field gave no heading
        self.mag_calibrated = False
        self.epoch = 0  # changes whenever gyro yaw starts again
        self.measured = None  # magnetic heading minus gyro yaw, lightly smoothed
        self.offset = None  # the same for the heading shown: follows slowly, and not into a disturbance
        self.mag_yaw = 0.0  # gyro yaw at the last compass sample
        self.compass_age = self.held = 0.0  # s with a compass; s that it has been too far off
        self.clock = None  # PC time minus board time of the fastest packet
        self.check = CompassCheck()
        self.level = (0.0, 0.0)  # roll and pitch the sensor shows when the aircraft is level
        self.recent = deque()  # (t, roll, pitch) of the last second
        self.heading_sync = 0.0  # set by the user: true direction minus compass, degrees
        self.speed_kt = self.alt_ft = None  # made up, by the simulator or the demo
        self.nav = GpsNav()  # the real ones
        self.gnss = None  # what the receiver last said
        self.gps = None  # GpsSim while the simulator is on
        self.shown = None  # attitude to show
        self.valid_since = None
        self.heading_known = False  # the filter has trusted its heading since the last start
        self.faults = {}  # text: when it last happened
        self.link_lost = 0
        self.fast = [0, 0, 0]  # samples in a row above MAX_RATE, for each axis

    def _late(self, t, now):
        """Seconds that this packet took longer than the fastest one: old data must not pass as new."""
        delay = now - t
        if self.att is None or self.clock is None or t < self.att.t:
            self.clock = delay
        self.clock = min(delay, self.clock + LATE_CREEP * max(0.0, now - self.att_time) if self.att else delay)
        return delay - self.clock

    def packet(self, p, now=None):
        now = time.monotonic() if now is None else now
        with self.lock:
            if isinstance(p, Att):
                sent = now - self._late(p.t, now)
                if p.mode not in VALID:
                    self.valid_since = None
                elif self.valid_since is None:
                    self.valid_since = now
                if p.mode not in VALID or (self.att and not 0 <= p.t - self.att.t < GAP_S):
                    self.offset = None
                    self.check.restart()
                    self.heading_known = False
                    self.epoch += 1
                    if self.gps:
                        self.gps.restart()
                    self.recent.clear()
                if self.att and self.att.mode == INS and p.mode in VALID and p.mode != INS:
                    self.faults["GPS LOST"] = now
                self.att, self.att_time, self.shown = p, sent, level_attitude(p, self.level)
                self.recent.append((p.t, p.roll, p.pitch))
                self.heading_known = self.heading_known or bool(p.heading_valid)
                while p.t - self.recent[0][0] > 1.0:
                    self.recent.popleft()
                if self.gps and p.mode in VALID:
                    self.shown = self.gps.step(self.shown)
                    self.speed_kt, self.alt_ft = self.gps.speed_kt, self.gps.alt_ft
            elif isinstance(p, Raw):
                self._rates(p.samples, now)
            elif isinstance(p, Nav):
                self.nav.update(p)
            elif isinstance(p, Gnss):
                self.gnss = p
            elif isinstance(p, Health):
                if self.health and p.t > self.health.t:
                    self._compare(self.health, p, now)
                self.health = p
            elif isinstance(p, Mag) and p.ok and self.att and self.att.mode in VALID:
                self.mag_heard = now
                r, t = math.radians(self.att.roll), math.radians(self.att.pitch)
                up = (-math.sin(r) * math.cos(t), math.sin(t), math.cos(r) * math.cos(t))  # sensor axes
                h = heading(up, (p.x, p.y, p.z))
                if h is not None:
                    turned = abs(wrap180(self.att.gyro_yaw - self.mag_yaw))
                    self._follow(h - self.att.gyro_yaw, min(0.5, max(0.0, now - self.mag_time)), turned)
                    self.mag_yaw = self.att.gyro_yaw
                    self.mag_time, self.mag_calibrated = now, bool(p.calibrated)
                    self.check.add(now, self.att.roll, self.att.pitch, self.att.gyro_yaw, self.measured)

    def _follow(self, diff, dt, turned):
        """diff: compass heading minus gyro yaw, dt seconds and `turned` degrees after the last one."""
        if self.offset is None:
            self.measured = self.offset = diff
            self.compass_age = self.held = 0.0
            return
        if dt == 0.0:
            return
        self.measured += wrap180(diff - self.measured) * dt / COMPASS_S
        dt += turned / TURN_DEG  # from here on it is the gyro that ages
        self.compass_age += dt
        gap = wrap180(self.measured - self.offset)
        self.held = self.held + dt if abs(gap) > DISTURBED_DEG and self.compass_age > FOLLOW_S else 0.0
        if self.held == 0.0 or self.held > HOLD_S:
            self.offset += gap * dt / min(FOLLOW_S, self.compass_age)  # a mean value at first
        self.offset = wrap180(self.offset)

    def _disturbed(self):
        return self.check.disturbed or self.held > COMPASS_S

    def _rates(self, samples, now):
        """After a movement that the gyro could not follow, attitude and heading are wrong."""
        for sample in samples:
            for i, name in enumerate(AXES):
                rate = abs(sample[i]) * GYRO_DPS
                self.fast[i] = self.fast[i] + 1 if rate > MAX_RATE else 0
                if self.fast[i] >= FAST_SAMPLES:
                    self.faults[f"{name} TOO FAST"] = now
                if rate >= GYRO_RANGE:
                    self.faults["SENSOR OVERLOAD"] = now

    def _compare(self, old, new, now):
        """The board counts faults; a count that rises is a new fault."""
        def rose(*names):
            return any(getattr(new, n) > getattr(old, n) for n in names)
        for text, happened in (("SENSOR DATA LOST", rose("gaps", "overruns", "i2c_errors", "pair_errors")),
                               ("SENSOR RESTARTED", rose("restarts")), ("SENSOR OVERLOAD", rose("saturated"))):
            if happened:
                self.faults[text] = now

    def _heading_agrees(self):
        return self.offset is not None and \
            abs(wrap180(self.att.gyro_yaw + self.offset - self.att.yaw)) <= MAX_HEADING_ERROR

    def heading_proved(self):
        """The filter trusts its heading, and the compass heading on the screen agrees with it."""
        with self.lock:
            return bool(self.att and self.att.heading_valid) and self._heading_agrees() and not self._disturbed()

    def alarms(self, link_lost=0, now=None):
        """Texts to warn with. link_lost: packets lost or damaged on the way from the board so far."""
        now = time.monotonic() if now is None else now
        with self.lock:
            if link_lost > self.link_lost:
                self.faults["LINK DATA LOST"] = now
            self.link_lost = link_lost
            # Before the filter has seen some turns it cannot know: that is a status text, not an alarm
            if self.heading_known and self.mag_calibrated and self.offset is not None and \
                    not (self.att.heading_valid and self._heading_agrees()):
                self.faults["HEADING UNCERTAIN"] = now
            out = [text for text, t in self.faults.items() if now - t < ALARM_S]
            if self.att is None or self.att.mode not in VALID or now - self.att_time > STALE_S:
                return sorted(out, key=importance)  # the horizon itself shows that it is gone
            if now - max(self.mag_time, self.valid_since) > 2.0:
                out.append("COMPASS LOST" if now - self.mag_heard > 2.0 else "COMPASS DISTURBED")
            elif self._disturbed() and self.mag_calibrated:
                out.append("COMPASS DISTURBED")
            if self.att.tilt_sigma > MAX_DOUBT_DEG:
                out.append("HORIZON UNCERTAIN")
            if self.health and self.health.vibration_g > MAX_VIBRATION_G:
                out.append("HIGH VIBRATION")
            return sorted(out, key=importance)

    def set_level(self, now=None):
        """Present attitude becomes zero. Returns why not, or None when done."""
        now = time.monotonic() if now is None else now
        with self.lock:
            if self.att is None or self.att.mode not in VALID or now - self.att_time > STALE_S:
                return "LEVEL: NO ATTITUDE"
            if self.att.tilt_sigma > MAX_DOUBT_DEG:
                return "LEVEL: HORIZON UNCERTAIN"
            _, rolls, pitches = zip(*self.recent, strict=True)
            if self.recent[-1][0] - self.recent[0][0] < 0.8 or max(rolls) - min(rolls) > 0.5 or \
                    max(pitches) - min(pitches) > 0.5 or abs(self.att.turn) > MAX_LEVEL_TURN:
                return "LEVEL: HOLD STILL"
            roll, pitch = sum(rolls) / len(rolls), sum(pitches) / len(pitches)
            if abs(roll) > LEVEL_MAX or abs(pitch) > LEVEL_MAX:
                return f"LEVEL: MORE THAN {LEVEL_MAX:.0f}°"
            self._use_level((roll, pitch))
            return None

    def clear_level(self):
        with self.lock:
            self._use_level((0.0, 0.0))

    def _use_level(self, level):
        self.level = level
        if self.att:
            self.shown = level_attitude(self.att, level)
        if self.gps:
            self.gps.relevel()

    def _compass(self, now):
        fresh = self.att and self.att.mode in VALID and now - self.att_time <= STALE_S and now - self.mag_time < 1.0
        if not fresh or self.offset is None:
            return None
        return (level_attitude(self.att, self.level).gyro_yaw + self.offset) % 360

    def compass(self, now=None):
        """Measured heading without the user's correction, also while GPS is simulated."""
        with self.lock:
            return self._compass(time.monotonic() if now is None else now)

    def simulate_gps(self, on):
        with self.lock:
            att = level_attitude(self.att, self.level) if self.att else None
            self.gps = GpsSim() if on else None
            self.shown = self.gps.step(att) if on and att and att.mode in VALID else att
            self.speed_kt, self.alt_ft = (self.gps.speed_kt, self.gps.alt_ft) if on else (None, None)
            self.epoch += 1  # yaw has jumped

    def _navigation(self):
        fresh = self.att and self.nav.last and abs(self.att.t - self.nav.last.t) < NAV_STALE_S
        return self.nav if fresh and self.nav.last.valid else None

    def navigation(self):
        """GpsNav with real position and velocity, or None when they must not be shown."""
        with self.lock:
            return self._navigation()

    def satellites(self):
        """Used by the receiver, or None when it does not answer."""
        with self.lock:
            fresh = self.att and self.gnss and self.gnss.ok and abs(self.att.t - self.gnss.t) < 2.5
            return self.gnss.satellites if fresh else None

    def view(self, now=None):
        """(status, attitude, heading, speed, altitude); status is OK, ALIGN, FAIL or NO DATA."""
        now = time.monotonic() if now is None else now
        with self.lock:
            if self.att is None or now - self.att_time > STALE_S:
                return "NO DATA", None, None, None, None
            nav = None if self.gps else self._navigation()
            speed, alt = (nav.speed_kt, nav.alt_ft) if nav else (self.speed_kt, self.alt_ft)
            if self.att.mode == ALIGN:
                return "ALIGN", None, None, speed, alt
            if self.att.mode not in VALID:
                return "FAIL", None, None, speed, alt
            if self.gps:
                return "OK", self.shown, self.shown.yaw, speed, alt
            hdg = self._compass(now)
            if hdg is not None:
                hdg = (hdg + self.heading_sync) % 360
            return "OK", self.shown, hdg, speed, alt

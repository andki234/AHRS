# SPDX-License-Identifier: GPL-3.0-or-later
"""AHRS display. Usage: .venv/Scripts/python display/ahrs_display.py [COM12] [--gyro] [--gps-sim] [--sim]

Keys: P or LEVEL = present roll and pitch become zero (sensor still, on the table), Shift+P = clear,
Up/Down = brightness, F = full screen,
S or right click = settings (display style, brightness, level, heading sync, calibration),
H = heading bug to present heading,
M = GPS simulator on/off (starts over ESSP, steered by tilting the sensor),
G = heading gyro FREE/SLAVED, C (or the classic PUSH knob) = set the free gyro to the compass.
Mouse wheel: turns the card in FREE, otherwise moves the heading bug.
The sensor's Y arrow points forward and its parts side points up."""
import argparse
import math
import sys
import threading
import time
from collections import deque
from types import SimpleNamespace

import calibrate
import classic_panel
import heading_glass
import pfd_full
from ahrs_link import GYRO_DPS, Att, Health, Mag, Raw, Reader, heading
from compass_check import CompassCheck
from gps_sim import GpsSim
from heading_gyro import HeadingGyro
from PySide6.QtCore import QPointF, QRectF, QSettings, Qt, QTimer
from PySide6.QtGui import QColor, QFont, QLinearGradient, QPainter, QPainterPath, QPen, QPolygonF
from PySide6.QtWidgets import (
    QApplication,
    QCheckBox,
    QComboBox,
    QDialog,
    QFormLayout,
    QLabel,
    QPushButton,
    QSlider,
    QSpinBox,
    QWidget,
)

W, H = 640, 480
H_ALL = 874  # with the heading rose below the horizon
CELL = 400  # classic style: four places, each this wide and high
DG_X, DG_Y = 1.5 * CELL, 1.5 * CELL
KEYS = {"full": pfd_full.KEYS,  # soft keys at the bottom; the classic instruments have no heading bug
        "glass": ("BUG SYNC", "FREE", "SET CMPS", "GPS SIM", "LEVEL", "DIM", "BRIGHT", "SETTINGS"),
        "classic": ("FREE", "SET CMPS", "GPS SIM", "LEVEL", "DIM", "BRIGHT", "SETTINGS")}
CX, CY = 319, 269  # aircraft symbol
PX_PER_DEG = 6.15
ARC_Y, ARC_R = 301, 205
STALE_S = 0.2
ALIGN, RUNNING = 0, 1
VALID = (RUNNING, 3, 4)  # without GPS, with GPS, GPS just lost
ALARM_S = 10  # how long a passing fault stays on the screen
MAX_VIBRATION_G = 0.3  # RMS per axis; in the simulator 0.25 is harmless, at 0.5 the horizon can go wrong unnoticed
MAX_DOUBT_DEG = 4.0  # the filter's own 1-sigma; it hides the horizon at 8
MAX_HEADING_ERROR = 15.0  # degrees between the heading shown and the filter's own; its limit for a valid heading
LEVEL_MAX = 15.0  # degrees; more is a mounting error, not something to correct here
STANDARD_RATE = 3.0  # deg/s
GYRO_RANGE = 500.0  # deg/s about each axis
MAX_RATE = 400.0  # deg/s; warn before the gyro reaches its range
FAST_SAMPLES = 4  # in a row, 10 ms; a knock is shorter
AXES = ("PITCH", "ROLL", "YAW")  # sensor axes X right, Y forward, Z up
STYLES = {"full": "Full screen glass", "glass": "Glass heading gyro", "classic": "Classic instruments"}

WHITE, YELLOW = QColor("#ffffff"), QColor("#ffff3c")
AMBER, RED = QColor("#ffb400"), QColor("#ff2020")
PANEL = QColor(20, 20, 20, 165)
CENTER = Qt.AlignmentFlag.AlignCenter


def font(px, bold=False):
    f = QFont("Segoe UI")
    f.setPixelSize(px)
    if bold:
        f.setWeight(QFont.Weight.DemiBold)
    return f


def wrap180(a):
    return (a + 180) % 360 - 180


def level_attitude(att, level):
    """Attitude of the aircraft when the sensor shows `level` = (roll, pitch) with the aircraft level."""
    if level == (0.0, 0.0):
        return att
    r, p, r0, p0 = (math.radians(x) for x in (att.roll, att.pitch, *level))
    down = (-math.sin(p), math.cos(p) * math.sin(r), math.cos(p) * math.cos(r))  # seen from the sensor
    x = math.cos(p0) * down[0] + math.sin(p0) * (math.sin(r0) * down[1] + math.cos(r0) * down[2])
    y = math.cos(r0) * down[1] - math.sin(r0) * down[2]
    z = -math.sin(p0) * down[0] + math.cos(p0) * (math.sin(r0) * down[1] + math.cos(r0) * down[2])
    return att._replace(roll=math.degrees(math.atan2(y, z)), pitch=math.degrees(-math.asin(max(-1.0, min(1.0, x)))),
                        slip=att.slip - math.sin(r0) * math.cos(p0))


class State:
    """Latest values. Everything is None or invalid until real data has arrived."""

    def __init__(self):
        self.lock = threading.Lock()
        self.att = self.health = None
        self.att_time = self.mag_time = -1e9
        self.mag_calibrated = False
        self.epoch = 0  # changes whenever gyro yaw starts again
        self.offset = None  # magnetic heading minus gyro yaw
        self.check = CompassCheck()
        self.level = (0.0, 0.0)  # roll and pitch the sensor shows when the aircraft is level
        self.recent = deque()  # (t, roll, pitch) of the last second
        self.heading_sync = 0.0  # set by the user: true direction minus compass, degrees
        self.speed_kt = self.alt_ft = None  # filled by GPS later
        self.gps = None  # GpsSim while the simulator is on
        self.shown = None  # attitude to show
        self.valid_since = None
        self.heading_known = False  # the filter has trusted its heading since the last start
        self.faults = {}  # text: when it last happened
        self.link_lost = 0
        self.fast = [0, 0, 0]  # samples in a row above MAX_RATE, for each axis

    def packet(self, p, now=None):
        now = time.monotonic() if now is None else now
        with self.lock:
            if isinstance(p, Att):
                if p.mode not in VALID:
                    self.valid_since = None
                elif self.valid_since is None:
                    self.valid_since = now
                if p.mode not in VALID or (self.att and p.t < self.att.t):
                    self.offset = None
                    self.check.restart()
                    self.heading_known = False
                    self.epoch += 1
                    if self.gps:
                        self.gps.restart()
                    self.recent.clear()
                self.att, self.att_time, self.shown = p, now, level_attitude(p, self.level)
                self.recent.append((p.t, p.roll, p.pitch))
                self.heading_known = self.heading_known or bool(p.heading_valid)
                while p.t - self.recent[0][0] > 1.0:
                    self.recent.popleft()
                if self.gps and p.mode in VALID:
                    self.shown = self.gps.step(self.shown)
                    self.speed_kt, self.alt_ft = self.gps.speed_kt, self.gps.alt_ft
            elif isinstance(p, Raw):
                self._rates(p.samples, now)
            elif isinstance(p, Health):
                if self.health and p.t > self.health.t:
                    self._compare(self.health, p, now)
                self.health = p
            elif isinstance(p, Mag) and p.ok and self.att and self.att.mode in VALID:
                r, t = math.radians(self.att.roll), math.radians(self.att.pitch)
                up = (-math.sin(r) * math.cos(t), math.sin(t), math.cos(r) * math.cos(t))  # sensor axes
                h = heading(up, (p.x, p.y, p.z))
                if h is not None:
                    # The gyro gives fast motion, the compass pulls slowly (2 s at 80 Hz)
                    diff = h - self.att.yaw
                    self.offset = diff if self.offset is None else self.offset + wrap180(diff - self.offset) / 160
                    self.mag_time, self.mag_calibrated = now, bool(p.calibrated)
                    self.check.add(now, self.att.roll, self.att.pitch, self.att.yaw, self.offset)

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
        return self.offset is not None and abs(wrap180(self.offset)) <= MAX_HEADING_ERROR

    def heading_proved(self):
        """The filter trusts its heading, and the compass heading on the screen agrees with it."""
        with self.lock:
            return bool(self.att and self.att.heading_valid) and self._heading_agrees() and not self.check.disturbed

    def alarms(self, link_lost=0, now=None):
        """Texts to warn with. link_lost: packets lost or damaged on the way from the board so far."""
        now = time.monotonic() if now is None else now
        with self.lock:
            if link_lost > self.link_lost:
                self.faults["USB DATA LOST"] = now
            self.link_lost = link_lost
            # Before the filter has seen some turns it cannot know: that is a status text, not an alarm
            if self.heading_known and self.mag_calibrated and self.offset is not None and \
                    not (self.att.heading_valid and self._heading_agrees()):
                self.faults["HEADING UNCERTAIN"] = now
            out = [text for text, t in self.faults.items() if now - t < ALARM_S]
            if self.att is None or self.att.mode not in VALID or now - self.att_time > STALE_S:
                return out  # the horizon itself shows that it is gone
            if now - max(self.mag_time, self.valid_since) > 2.0:
                out.append("COMPASS LOST")
            elif self.check.disturbed and self.mag_calibrated:
                out.append("COMPASS DISTURBED")
            if self.att.tilt_sigma > MAX_DOUBT_DEG:
                out.append("HORIZON UNCERTAIN")
            if self.health and self.health.vibration_g > MAX_VIBRATION_G:
                out.append("HIGH VIBRATION")
            return out

    def set_level(self, now=None):
        """Present attitude becomes zero. Returns why not, or None when done."""
        now = time.monotonic() if now is None else now
        with self.lock:
            if self.att is None or self.att.mode not in VALID or now - self.att_time > STALE_S:
                return "LEVEL: NO ATTITUDE"
            _, rolls, pitches = zip(*self.recent, strict=True)
            if self.recent[-1][0] - self.recent[0][0] < 0.8 or max(rolls) - min(rolls) > 0.5 or \
                    max(pitches) - min(pitches) > 0.5:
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
        return (self.att.yaw + self.offset) % 360 if fresh and self.offset is not None else None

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

    def view(self, now=None):
        """(status, attitude, heading, speed, altitude); status is OK, ALIGN, FAIL or NO DATA."""
        now = time.monotonic() if now is None else now
        with self.lock:
            if self.att is None or now - self.att_time > STALE_S:
                return "NO DATA", None, None, None, None
            if self.att.mode == ALIGN:
                return "ALIGN", None, None, self.speed_kt, self.alt_ft
            if self.att.mode not in VALID:
                return "FAIL", None, None, self.speed_kt, self.alt_ft
            if self.gps:
                return "OK", self.shown, self.shown.yaw, self.speed_kt, self.alt_ft
            hdg = self._compass(now)
            if hdg is not None:
                hdg = (hdg + self.heading_sync) % 360
            return "OK", self.shown, hdg, self.speed_kt, self.alt_ft


class Settings(QDialog):
    """Changes apply at once and are remembered."""

    def __init__(self, display):
        super().__init__(display)
        self.d = display
        self.setWindowTitle("AHRS settings")
        self.style_box = QComboBox()
        for key, name in STYLES.items():
            self.style_box.addItem(name, key)
        self.style_box.setCurrentIndex(self.style_box.findData(display.gyro_style))
        self.style_box.currentIndexChanged.connect(lambda _: display.set_style(self.style_box.currentData()))
        self.free = QCheckBox("Free gyro (set by hand, not to the compass)", checked=display.gyro.free)
        self.free.toggled.connect(lambda on: on != display.gyro.free and display.gyro.toggle(*display.gyro_input()))
        self.gps = QCheckBox("Simulate GPS (starts over ESSP, tilt the sensor to fly)", checked=bool(display.state.gps))
        self.gps.setEnabled(not isinstance(display.source, Simulator))
        self.gps.toggled.connect(display.set_gps_sim)
        self.light = QSlider(Qt.Orientation.Horizontal, minimum=20, maximum=100, value=round(display.brightness * 100))
        self.light.valueChanged.connect(lambda v: display.set_brightness(v / 100))
        self.sync = QLabel()
        level, clear = QPushButton("Level: roll and pitch to 0 now"), QPushButton("Clear")
        level.clicked.connect(lambda: (display.set_level(), self.show_sync()))
        clear.clicked.connect(lambda: (display.set_level(clear=True), self.show_sync()))
        self.points = QSpinBox(minimum=0, maximum=359, value=180, wrapping=True, suffix="°")
        self.hsync = QLabel()
        here, hclear = QPushButton("Sensor points this way now"), QPushButton("Clear")
        here.clicked.connect(lambda: (display.sync_heading(self.points.value()), self.show_sync()))
        hclear.clicked.connect(lambda: (display.sync_heading(None), self.show_sync()))
        compass, both = QPushButton("Calibrate compass"), QPushButton("Calibrate accelerometer and compass")
        for button, first in ((compass, "mag"), (both, "accel")):
            button.setEnabled(not isinstance(display.source, Simulator))
            button.clicked.connect(lambda _, first=first: (self.accept(), display.calibrate(first)))
        form = QFormLayout(self)
        for name, w in (("Display style", self.style_box), ("", self.free), ("GPS", self.gps),
                        ("Brightness", self.light), ("Level", self.sync), ("", level), ("", clear),
                        ("Heading sync", self.hsync), ("Direction", self.points), ("", here), ("", hclear),
                        ("Calibration", compass), ("", both)):
            form.addRow(name, w)
        self.show_sync()

    def show_sync(self):
        roll, pitch = self.d.state.level
        self.sync.setText(self.d.message() or f"roll {roll:+.1f}°, pitch {pitch:+.1f}°")
        compass = self.d.state.compass()
        measured = "no compass" if compass is None else f"compass {compass:.0f}°"
        self.hsync.setText(f"{self.d.state.heading_sync:+.1f}° ({measured})")


class Display(QWidget):
    def __init__(self, state, source, sinks=()):
        super().__init__()
        self.state, self.source = state, source
        self.sinks = sinks  # list of functions that get every packet from the board
        self.calibration = None
        self.settings = QSettings("ahs", "display")
        state.level = (float(self.settings.value("level_roll", 0.0)), float(self.settings.value("level_pitch", 0.0)))
        self.note, self.note_time = "", -1e9
        self.warned = set()
        self.brightness = float(self.settings.value("brightness", 1.0))
        state.heading_sync = float(self.settings.value("heading_sync", 0.0))
        self.setWindowTitle("AHRS")
        self.gyro = HeadingGyro()
        style = self.settings.value("display_style", "full")
        self.bug = float(self.settings.value("heading_bug", 360))
        self.show_style(style if style in STYLES else "full")
        self.timer = QTimer(self, timeout=self.update)
        self.timer.start(16)

    def keyPressEvent(self, e):
        k = e.key()
        if k == Qt.Key.Key_P:
            self.set_level(clear=bool(e.modifiers() & Qt.KeyboardModifier.ShiftModifier))
        elif k in (Qt.Key.Key_Up, Qt.Key.Key_Down):
            self.set_brightness(self.brightness + (0.1 if k == Qt.Key.Key_Up else -0.1))
        elif k == Qt.Key.Key_S:
            Settings(self).exec()
        elif k == Qt.Key.Key_C:
            self.gyro.align(*self.gyro_input())
        elif k == Qt.Key.Key_H:
            self.sync_bug()
        elif k == Qt.Key.Key_M:
            self.set_gps_sim(not self.state.gps)
        elif k == Qt.Key.Key_G:
            self.gyro.toggle(*self.gyro_input())
        elif k == Qt.Key.Key_F:
            self.showNormal() if self.isFullScreen() else self.showFullScreen()
        elif k == Qt.Key.Key_Escape and self.isFullScreen():
            self.showNormal()

    def set_level(self, clear=False):
        if clear:
            self.state.clear_level()
        self.note, self.note_time = "" if clear else self.state.set_level() or "", time.monotonic()
        self.settings.setValue("level_roll", self.state.level[0])
        self.settings.setValue("level_pitch", self.state.level[1])

    def message(self):
        """Why LEVEL was refused, for three seconds."""
        return self.note if time.monotonic() - self.note_time < 3 else ""

    def level_text(self):
        roll, pitch = self.state.level
        return self.message() or (f"LEVEL {roll:+.0f}°/{pitch:+.0f}°" if max(abs(roll), abs(pitch)) > 0.05 else "")

    def calibrate(self, first):
        """Open the calibration window. It shares the port with the display, which keeps running."""
        if self.calibration:
            self.calibration.raise_()
            return
        session = calibrate.Session(first)

        def closed():
            self.sinks.remove(session.packet)
            self.calibration = None
        self.sinks.append(session.packet)
        self.calibration = calibrate.Window(session, self.source, closed)
        self.calibration.show()

    def closeEvent(self, e):
        if self.calibration:
            self.calibration.close()
        super().closeEvent(e)

    def sync_text(self):
        return f"HDG SYNC {self.state.heading_sync:+.0f}°" if abs(self.state.heading_sync) > 0.05 else ""

    def heading_note(self, hdg):
        """Where the heading comes from and what is wrong with it."""
        if hdg is None:
            return "NO HEADING"
        if self.state.gps:
            return "HDG SIM"
        if not self.state.mag_calibrated:
            return "HDG NOT CALIBRATED"
        return "HDG MAG" if self.state.heading_proved() else "HDG NOT PROVED"

    def sync_heading(self, direction):
        """The sensor points in this direction now; None removes the correction."""
        compass = self.state.compass()
        if direction is not None and compass is None:
            return
        self.state.heading_sync = 0.0 if direction is None else wrap180(direction - compass)
        self.settings.setValue("heading_sync", self.state.heading_sync)
        if self.gyro.free:
            self.gyro.align(*self.gyro_input())

    def set_gps_sim(self, on):
        """Not remembered: the display always starts without made-up data."""
        if isinstance(self.source, Simulator) or on == bool(self.state.gps):
            return
        self.state.simulate_gps(on)
        self.gyro.align(*self.gyro_input())

    def set_brightness(self, v):
        self.brightness = min(1.0, max(0.2, v))
        self.settings.setValue("brightness", self.brightness)

    def set_style(self, style):
        self.show_style(style)
        self.settings.setValue("display_style", style)

    def show_style(self, style):
        """Change the style without remembering it."""
        self.gyro_style = style
        self.logical = {"full": (pfd_full.W, pfd_full.H), "glass": (W, H_ALL + pfd_full.KEYS_H),
                        "classic": (2 * CELL, 2 * CELL + pfd_full.KEYS_H)}[style]
        if not (self.isFullScreen() or self.isMaximized()):
            self.resize(*{"full": (1024, 768), "glass": (590, 837), "classic": (800, 834)}[style])

    def to_logical(self, pos):
        w, h = self.logical
        s = min(self.width() / w, self.height() / h)
        return (pos.x() - (self.width() - w * s) / 2) / s, (pos.y() - (self.height() - h * s) / 2) / s

    def unusual(self):
        att = self.state.view()[1]
        return bool(att) and pfd_full.unusual(att.roll, att.pitch)

    def sync_bug(self):
        _, att, hdg, *_ = self.state.view()
        shown = self.gyro.heading(att.yaw if att else None, self.state.epoch, hdg)
        if shown is not None:
            self.bug = round(shown) % 360
            self.settings.setValue("heading_bug", self.bug)

    def soft_key(self, name):
        {"BUG SYNC": self.sync_bug, "GPS SIM": lambda: self.set_gps_sim(not self.state.gps),
         "FREE": lambda: self.gyro.toggle(*self.gyro_input()),
         "LEVEL": self.set_level, "SET CMPS": lambda: self.gyro.align(*self.gyro_input()),
         "DIM": lambda: self.set_brightness(self.brightness - 0.1),
         "BRIGHT": lambda: self.set_brightness(self.brightness + 0.1),
         "SETTINGS": lambda: Settings(self).exec()}[name]()

    def contextMenuEvent(self, _):
        Settings(self).exec()

    def gyro_input(self):
        _, att, hdg, *_ = self.state.view()
        return att.yaw if att else None, self.state.epoch, hdg

    def on_knob(self, pos):
        x, y = self.to_logical(pos)
        return self.gyro.on_knob(x - DG_X, y - DG_Y)

    def mousePressEvent(self, e):
        if e.button() != Qt.MouseButton.LeftButton:
            return
        w, h = self.logical
        name = pfd_full.key_at(*self.to_logical(e.position()), KEYS[self.gyro_style], w, h - pfd_full.KEYS_H)
        if name:
            if not (self.gyro_style == "full" and self.unusual()):  # the full screen hides its keys then
                self.soft_key(name)
        elif self.gyro_style == "classic" and self.on_knob(e.position()):
            self.gyro.align(*self.gyro_input())

    def wheelEvent(self, e):
        steps = e.angleDelta().y() / 120
        if self.gyro.free:
            self.gyro.turn(steps)
        elif self.gyro_style != "classic":
            self.bug = (self.bug + steps) % 360
            self.settings.setValue("heading_bug", self.bug)

    def paintEvent(self, _):
        status, att, hdg, speed, alt = self.state.view()
        g = QPainter(self)
        g.setRenderHint(QPainter.RenderHint.Antialiasing)
        g.fillRect(self.rect(), Qt.GlobalColor.black)
        w, h = self.logical
        s = min(self.width() / w, self.height() / h)
        g.translate((self.width() - w * s) / 2, (self.height() - h * s) / 2)
        g.scale(s, s)
        if self.gyro_style == "full":
            g.setClipRect(QRectF(0, 0, w, h))
            self.full_screen(g, status, att, hdg, speed, alt)
        elif self.gyro_style == "glass":
            self.panels(g, status, att, hdg, speed, alt)
        else:
            self.classic(g, status, att, hdg, speed, alt)
        if self.gyro_style != "full":  # the full screen draws its own keys
            g.setClipping(False)
            pfd_full.draw_keys(g, {"FREE": self.gyro.free, "GPS SIM": bool(self.state.gps)},
                               KEYS[self.gyro_style], w, h - pfd_full.KEYS_H)
        self.warn(g, status, w)
        if self.brightness < 1.0:
            g.setClipping(False)
            g.fillRect(QRectF(0, 0, w, h), QColor(0, 0, 0, int(255 * (1 - self.brightness))))
        g.end()

    def warn(self, g, status, width):
        decoder = getattr(self.source, "decoder", None)
        alarms = self.state.alarms(decoder.lost + decoder.bad if decoder else 0)
        now = {*alarms, *({status} if status in ("FAIL", "NO DATA") else ())}
        if now - self.warned:
            QApplication.beep()
        self.warned = now
        g.setFont(font(15, True))
        x, y = {"full": (pfd_full.CX, 316), "glass": (width / 2, 310),
                "classic": (1.5 * CELL, CELL / 2 + 24)}[self.gyro_style]  # just below the aircraft symbol
        if len(alarms) > 3:
            alarms[2:] = [f"+ {len(alarms) - 2} MORE FAULTS"]
        for i, text in enumerate(alarms):
            box = QRectF(x - 110, y + 27 * i, 220, 25)
            g.fillRect(box, AMBER)
            g.setPen(Qt.GlobalColor.black)
            g.drawText(box, CENTER, text)

    def full_screen(self, g, status, att, hdg, speed, alt):
        demo, gps = isinstance(self.source, Simulator), self.state.gps
        notes = ["SIMULATION"] if demo else ["GPS SIMULATION"] if gps else []
        if self.level_text():
            notes.append(self.level_text())
        if self.sync_text():
            notes.append(self.sync_text())
        detail = {"ALIGN": "Keep the sensor still", "FAIL": "Sensor not answering"}.get(status, self.source.status)
        pfd_full.draw(g, SimpleNamespace(
            status=status, detail=detail, att=att, hdg=hdg,
            shown=self.gyro.heading(att.yaw if att else None, self.state.epoch, hdg), speed=speed, alt=alt,
            bug=self.bug, free=self.gyro.free, notes=notes, clock=time.strftime("%H:%M:%S"),
            calibrated=self.state.mag_calibrated, proved=self.state.heading_proved(),
            unusual=self.unusual(), gps=gps, demo=demo))

    def panels(self, g, status, att, hdg, speed, alt):
        self.heading_rose(g, att, hdg)
        g.setClipRect(QRectF(0, 0, W, H))
        if att:
            self.horizon(g, att.roll, att.pitch)
            self.roll_arc(g, att.roll)
            self.aircraft(g)
            self.slip(g, att.slip, att.turn)
        else:
            g.fillRect(QRectF(0, 0, W, H), QColor("#101010"))
            self.no_attitude(g, status)
        gps = speed is not None
        self.tape(g, QRectF(0, 131, 62, 278), speed, 10, "KTS", "GS", right=False)
        self.tape(g, QRectF(577, 131, 63, 278), alt, 100, "FEET", "GPS ALT", right=True)
        self.heading_tape(g, hdg)
        g.setFont(font(11, True))
        g.setPen(AMBER)
        if self.state.gps:
            g.drawText(QRectF(70, 48, 240, 16), Qt.AlignmentFlag.AlignLeft, "GPS SIMULATION: NOT REAL HEADING")
        elif att and not gps:
            g.drawText(QRectF(70, 48, 240, 16), Qt.AlignmentFlag.AlignLeft, "NO GPS: ATT DEGRADED IN TURNS")
        if isinstance(self.source, Simulator):
            g.drawText(QRectF(70, 48, 240, 16), Qt.AlignmentFlag.AlignLeft, "SIMULATION")
        g.drawText(QRectF(70, 62, 240, 16), Qt.AlignmentFlag.AlignLeft, self.level_text())

    def heading_rose(self, g, att, hdg):
        shown = self.gyro.heading(att.yaw if att else None, self.state.epoch, hdg)
        back = QLinearGradient(0, H, 0, H_ALL)
        back.setColorAt(0, QColor("#26354a"))
        back.setColorAt(1, QColor("#0d131c"))
        g.fillRect(QRectF(0, H, W, H_ALL - H), back)
        g.save()
        g.translate(W / 2, H + 222)
        heading_glass.draw(g, shown, att.turn if att else 0.0, self.bug, self.gyro.free,
                           source="GPS SIM" if self.state.gps else "MAG")
        g.restore()

    def classic(self, g, status, att, hdg, speed, alt):
        """Horizon above heading gyro, and needle and ball to the left, as in the usual six-instrument panel."""
        g.fillRect(QRectF(0, 0, 2 * CELL, 2 * CELL), QColor("#1d1f21"))
        shown = self.gyro.heading(att.yaw if att else None, self.state.epoch, hdg)
        title = "ATT FAIL" if status == "FAIL" else status
        detail = {"ALIGN": "Keep the sensor still", "FAIL": "Sensor not answering"}.get(status, self.source.status)
        for x, y, draw in ((1.5, 0.5, lambda: classic_panel.attitude(g, att, title, detail)),
                           (0.5, 1.5, lambda: classic_panel.turn_and_slip(g, att)),
                           (1.5, 1.5, lambda: self.gyro.draw(g, shown))):
            g.save()
            g.translate(x * CELL, y * CELL)
            draw()
            g.restore()
        self.classic_text(g, att, hdg, speed, alt)

    def classic_text(self, g, att, hdg, speed, alt):
        for y, name, value in ((40, "GROUND SPEED  KT", speed), (150, "GPS ALTITUDE  FT", alt)):
            g.setPen(QColor("#b8b8b8"))
            g.setFont(font(15))
            g.drawText(QRectF(60, y, 280, 22), CENTER, name)
            g.setPen(QPen(QColor("#5e5e5e"), 2))
            g.setBrush(QColor("#0b0b0b"))
            g.drawRoundedRect(QRectF(100, y + 26, 200, 54), 6, 6)
            g.setPen(AMBER if value is None else WHITE)
            g.setFont(font(24 if value is None else 34, True))
            g.drawText(QRectF(100, y + 26, 200, 54), CENTER, "NO GPS" if value is None else f"{value:.0f}")
        notes = ["SIMULATION" if isinstance(self.source, Simulator) else
                 "GPS SIMULATION: NOT REAL HEADING" if self.state.gps else
                 "NO GPS: ATT DEGRADED IN TURNS" if att and speed is None else "",
                 self.heading_note(hdg), self.sync_text(), self.level_text(), "FREE GYRO" if self.gyro.free else ""]
        g.setPen(AMBER)
        g.setFont(font(15, True))
        for i, text in enumerate(n for n in notes if n):
            g.drawText(QRectF(10, 268 + 22 * i, 380, 22), CENTER, text)

    def horizon(self, g, roll, pitch):
        g.save()
        g.translate(CX, CY)
        g.rotate(-roll)
        y0 = pitch * PX_PER_DEG
        far = 2000
        sky = QLinearGradient(0, y0 - 230, 0, y0)
        sky.setColorAt(0, QColor("#3763f6"))
        sky.setColorAt(1, QColor("#80ecf6"))
        ground = QLinearGradient(0, y0, 0, y0 + 215)
        ground.setColorAt(0, QColor("#cb8c2f"))
        ground.setColorAt(1, QColor("#93402b"))
        g.fillRect(QRectF(-far, y0 - far, 2 * far, far), sky)
        g.fillRect(QRectF(-far, y0, 2 * far, far), ground)
        g.setFont(font(20))
        for d in range(-90, 91, 5):
            y = y0 - d * PX_PER_DEG
            if d == 0 or abs(y) > 135:
                continue
            c = QColor(WHITE)
            c.setAlphaF(max(0.0, min(1.0, (135 - abs(y)) / 70)))
            g.setPen(QPen(c, 3))
            half = 103 if d % 10 == 0 else 51
            g.drawLine(QPointF(-half, y), QPointF(half, y))
            if d % 10 == 0:
                for x in (-half - 44, half + 8):
                    g.drawText(QRectF(x, y - 13, 36, 26), CENTER, str(abs(d)))
        g.restore()

    def roll_arc(self, g, roll):
        g.save()
        g.translate(CX + 1, ARC_Y)
        g.rotate(-roll)
        g.setPen(QPen(QColor(255, 255, 255, 210), 3))
        g.setBrush(Qt.BrushStyle.NoBrush)
        g.drawArc(QRectF(-ARC_R, -ARC_R, 2 * ARC_R, 2 * ARC_R), 30 * 16, 120 * 16)
        for a in (-60, -45, -30, -15, 0, 15, 30, 45, 60):
            g.save()
            g.rotate(a)
            g.drawLine(QPointF(0, -ARC_R), QPointF(0, -ARC_R - 19))
            g.restore()
        g.restore()
        g.setPen(Qt.PenStyle.NoPen)
        g.setBrush(YELLOW)
        g.drawPolygon(QPolygonF([QPointF(320, 96), QPointF(331, 118), QPointF(320, 112), QPointF(309, 118)]))

    def aircraft(self, g):
        g.setPen(QPen(QColor(60, 60, 0), 1))
        g.setBrush(YELLOW)
        g.drawRect(QRectF(313, 264, 12, 12))
        g.drawPolygon(QPolygonF([QPointF(*p) for p in
                                 ((199, 264), (290, 264), (290, 288), (280, 288), (280, 274), (199, 274))]))
        g.drawPolygon(QPolygonF([QPointF(*p) for p in
                                 ((438, 264), (347, 264), (347, 288), (357, 288), (357, 274), (438, 274))]))

    def slip(self, g, slip, turn):
        g.setPen(Qt.PenStyle.NoPen)
        g.setBrush(QColor(50, 20, 12, 190))
        g.drawRoundedRect(QRectF(213, 413, 209, 45), 7, 7)
        x = 316 + max(-82.0, min(82.0, slip * 330))  # one ball width is about 6.5 degrees
        g.setBrush(QColor("#f3e8e4"))
        g.drawEllipse(QPointF(x, 435.5), 18.5, 18.5)
        g.setPen(QPen(WHITE, 2))
        for lx in (294, 337):
            g.drawLine(QPointF(lx, 414), QPointF(lx, 457))
        # Turn rate: outer marks are a standard-rate turn
        px = max(-104.0, min(104.0, turn / STANDARD_RATE * 70))
        g.setPen(Qt.PenStyle.NoPen)
        g.setBrush(QColor(50, 20, 12, 190))
        g.drawRect(QRectF(213, 463, 209, 9))
        g.setBrush(WHITE)
        g.drawRect(QRectF(min(316.0, 316 + px), 465, abs(px), 5))
        for mx in (246, 316, 386):
            g.drawRect(QRectF(mx - 1, 461, 2, 13))

    def tape(self, g, r, value, step, unit, name, right):
        g.setPen(QColor(255, 255, 255, 190))
        g.setFont(font(19))
        g.drawText(QRectF(r.left() - 6, 103, r.width() + 12, 24), CENTER, unit)
        g.setFont(font(19 if len(name) < 4 else 14))
        g.drawText(QRectF(r.left() - 6, 418, r.width() + 12, 24), CENTER, name)
        g.setPen(Qt.PenStyle.NoPen)
        g.setBrush(PANEL)
        path = QPainterPath()
        path.addRoundedRect(r.adjusted(0, 0, 8, 0) if right else r.adjusted(-8, 0, 0, 0), 6, 6)
        g.drawPath(path)
        if value is None:
            g.setPen(AMBER)
            g.setFont(font(17, True))
            g.drawText(r, CENTER, "NO\nGPS")
            return
        g.save()
        g.setClipRect(r)
        g.setPen(WHITE)
        g.setFont(font(16))
        base = round(value / step)
        for n in range(base - 4, base + 5):
            if n >= 0 or right:
                y = 270 - (n * step - value) / step * 40
                g.drawText(QRectF(r.left(), y - 12, r.width(), 24), CENTER, str(n * step))
        g.restore()
        g.setPen(Qt.PenStyle.NoPen)
        g.setBrush(WHITE)
        a, b, tip = (r.left(), W, r.left() - 8) if right else (r.right(), 0, r.right() + 8)
        g.drawPolygon(QPolygonF([QPointF(b, 256), QPointF(a, 256), QPointF(a, 262), QPointF(tip, 270),
                                 QPointF(a, 278), QPointF(a, 285), QPointF(b, 285)]))
        g.setPen(Qt.GlobalColor.black)
        g.setFont(font(20, True))
        g.drawText(QRectF(r.left(), 256, r.width(), 29), CENTER, f"{value:.0f}")

    def heading_tape(self, g, hdg):
        g.fillRect(QRectF(0, 0, W, 45), QColor("#1c3a86"))
        g.fillRect(QRectF(0, 44.5, W, 1.5), QColor(255, 255, 255, 200))
        g.setFont(font(20))
        if hdg is not None:
            for t in range(math.floor(hdg / 2) * 2 - 46, math.floor(hdg / 2) * 2 + 48, 2):
                x = 320 + (t - hdg) * 7.45
                c = QColor(WHITE)
                c.setAlphaF(max(0.0, min(1.0, (320 - abs(x - 320)) / 130)))
                g.setPen(QPen(c, 3))
                g.drawLine(QPointF(x, 0), QPointF(x, 14 if t % 10 == 0 else 7))
                if t % 10 == 0:
                    g.drawText(QRectF(x - 30, 17, 60, 26), CENTER, f"{(t - 1) % 360 + 1:03d}")
        g.fillRect(QRectF(291, 16, 61, 29), QColor("#050a18"))
        g.setPen(WHITE if hdg is not None else AMBER)
        g.setFont(font(20, True))
        g.drawText(QRectF(291, 16, 61, 29), CENTER,
                   f"{(round(hdg) - 1) % 360 + 1:03d}" if hdg is not None else "---")
        g.setPen(AMBER)
        g.setFont(font(11, True))
        g.drawText(QRectF(370, 48, 200, 16), Qt.AlignmentFlag.AlignRight,
                   self.heading_note(hdg))
        g.drawText(QRectF(370, 62, 200, 16), Qt.AlignmentFlag.AlignRight, self.sync_text())

    def no_attitude(self, g, status):
        if status == "ALIGN":
            g.setPen(AMBER)
            g.setFont(font(34, True))
            g.drawText(QRectF(70, 200, 500, 60), CENTER, "ALIGN")
            g.setFont(font(18))
            g.drawText(QRectF(70, 255, 500, 40), CENTER, "Keep the sensor still")
            return
        g.setPen(QPen(RED, 6))
        g.drawLine(QPointF(75, 60), QPointF(565, 465))
        g.drawLine(QPointF(565, 60), QPointF(75, 465))
        g.fillRect(QRectF(200, 222, 240, 84), QColor("#101010"))
        g.setFont(font(34, True))
        g.drawText(QRectF(200, 222, 240, 50), CENTER, "ATT FAIL" if status == "FAIL" else status)
        g.setFont(font(15))
        text = "Sensor not answering" if status == "FAIL" else self.source.status
        g.drawText(QRectF(200, 268, 240, 34), CENTER, text)


class Simulator(threading.Thread):
    """Made-up flight for looking at the display without hardware."""

    def __init__(self, state):
        super().__init__(daemon=True)
        self.state, self.status = state, "simulation"

    def run(self):
        t0, yaw = time.monotonic(), 180.0
        while True:
            t = time.monotonic() - t0
            roll = 25 * math.sin(t / 4)
            turn = roll / 7
            yaw = (yaw + turn * 0.02) % 360
            self.state.packet(Att(t, RUNNING, roll, 6 * math.sin(t / 5), yaw, turn, 0.05 * math.sin(t / 2)))
            with self.state.lock:
                self.state.offset, self.state.mag_time = 0.0, time.monotonic()
                self.state.speed_kt, self.state.alt_ft = 113 + 8 * math.sin(t / 6), 1200 + 150 * math.sin(t / 9)
            time.sleep(0.02)


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("port", nargs="?", help="default: find the board")
    a.add_argument("--sim", action="store_true", help="simulated flight, no hardware")
    a.add_argument("--gps-sim", action="store_true", help="start with the GPS simulator on")
    a.add_argument("--gyro", action="store_true", help="also open the live gyro window")
    a.add_argument("--style", choices=tuple(STYLES), help="display style for this run only")
    a.add_argument("--shot", help="save a picture after 4 s and quit")
    args = a.parse_args()
    app = QApplication(sys.argv[:1])
    state, windows = State(), []
    sinks = [state.packet]
    if args.gyro and not args.sim:
        import gyro_live
        store = gyro_live.Store()
        sinks.append(store.packet)
    if args.sim:
        source = Simulator(state)
    else:
        def fan_out(p):
            for f in tuple(sinks):  # the calibration window comes and goes
                f(p)
        source = Reader(args.port, fan_out)
        if args.gyro:
            windows.append(gyro_live.GyroWindow(store, source))
    windows.append(Display(state, source, sinks))
    if args.style:
        windows[-1].show_style(args.style)
    if args.sim:
        windows[-1].setWindowTitle("AHRS: SIMULATION")
    if args.gps_sim:
        windows[-1].set_gps_sim(True)
    source.start()
    for w in windows:
        w.show()
    if args.shot:
        def shot():
            windows[-1].grab().save(args.shot)
            print(state.view(), source.status, getattr(getattr(source, "decoder", None), "lost", ""))
            app.quit()
        QTimer.singleShot(4000, shot)
    sys.exit(app.exec())


if __name__ == "__main__":
    main()

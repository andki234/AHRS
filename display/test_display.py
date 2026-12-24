# SPDX-License-Identifier: GPL-3.0-or-later
"""Run: .venv/Scripts/python -m unittest discover -s display"""
import gc
import math
import random
import struct
import time
import unittest
from types import SimpleNamespace
from unittest import mock

import ahrs_display
import classic_panel
import gps_nav
import pfd_full
import soft_keys
from ahrs_link import (
    ATT,
    GYRO_DPS,
    HEADER,
    MAG,
    NAV,
    RAW,
    VERSION,
    Att,
    Calib,
    Decoder,
    Gnss,
    Health,
    Mag,
    Nav,
    Raw,
    crc16,
    heading,
)
from ble_reader import BleReader
from gps_sim import ESSP, GpsSim, distance_bearing
from heading_gyro import HeadingGyro
from PySide6.QtCore import QPoint, Qt
from PySide6.QtGui import QImage, QPainter
from PySide6.QtTest import QTest
from PySide6.QtWidgets import QApplication, QPushButton
from qt_garbage import collect_in_this_thread
from settings_dialog import Settings
from state import State, level_attitude


def frame(kind, seq, body):
    p = HEADER.pack(VERSION, kind, seq, 5_000_000) + body
    p += crc16(p).to_bytes(2, "little")
    return b"".join(bytes([len(b) + 1]) + b for b in p.split(b"\0")) + b"\0"


ATT_BODY = struct.pack("<B6fB2f", 1, 10, -5, 90, 3, 0.1, 2, 1, 4, 77)


class Link(unittest.TestCase):
    def test_packets_in_any_chunks(self):
        data = (frame(ATT, 1, ATT_BODY) + frame(RAW, 2, struct.pack("<IB6h", 7, 1, 1, 0, 3, 4, 5, -6))
                + frame(MAG, 3, struct.pack("<B3fB3f", 1, 0.1, 0, -0.4, 0, 0.1, 0, -0.4)))
        d, out = Decoder(), []
        for i in range(0, len(data), 5):
            out += d.feed(data[i : i + 5])
        self.assertEqual([type(p) for p in out], [Att, Raw, Mag])
        self.assertEqual((out[0].roll, out[0].pitch, out[1].samples), (10, -5, [(1, 0, 3, 4, 5, -6)]))
        self.assertEqual((out[0].tilt_sigma, out[0].heading_valid, out[0].heading_sigma), (2, 1, 4))
        self.assertEqual((d.bad, d.lost), (0, 0))

    def test_damage_is_dropped(self):
        good = frame(ATT, 1, ATT_BODY)
        for i in range(len(good) - 1):
            broken = bytearray(good)
            broken[i] ^= 0x41
            self.assertEqual(list(Decoder().feed(bytes(broken))), [], i)

    def test_impossible_values_are_dropped(self):
        for i in (1, 3, 9):
            for bad in (math.nan, math.inf, 1e9):
                v = [1, 10, -5, 90, 3, 0.1, 2, 1, 4, 77]
                v[i if bad != 1e9 else 1] = bad
                d = Decoder()
                self.assertEqual(list(d.feed(frame(ATT, 1, struct.pack("<B6fB2f", *v)))), [], v)
                self.assertEqual(d.bad, 1)
        self.assertEqual(list(Decoder().feed(frame(MAG, 3, struct.pack("<B3fB3f", 1, 0, 0, 0, 0, math.nan, 0, 0)))), [])

    def test_another_version_is_told(self):
        d = Decoder()
        p = HEADER.pack(VERSION + 1, ATT, 0, 1) + ATT_BODY
        p += crc16(p).to_bytes(2, "little")
        self.assertEqual(list(d.feed(b"".join(bytes([len(b) + 1]) + b for b in p.split(b"\0")) + b"\0")), [])
        self.assertEqual(d.other_version, VERSION + 1)

    def test_lost_packets_counted(self):
        d = Decoder()
        list(d.feed(frame(ATT, 65535, ATT_BODY) + frame(ATT, 2, ATT_BODY)))
        self.assertEqual(d.lost, 2)


class Bluetooth(unittest.TestCase):
    def test_packets_across_blocks(self):
        got = []
        r = BleReader(got.append)
        data = frame(ATT, 1, ATT_BODY) + frame(ATT, 2, ATT_BODY)
        r.data(None, bytearray(data[:70]))
        r.data(None, bytearray(data[70:]))
        self.assertEqual((len(got), r.decoder.bad, r.decoder.lost, r.status), (2, 0, 0, "Bluetooth"))

    def test_calibration_needs_the_cable(self):
        app = QApplication.instance() or QApplication([])
        d = ahrs_display.Display(State(), BleReader(lambda p: None))
        d.calibrate("accel")
        self.assertIsNone(d.calibration)
        self.assertEqual(d.message(), "CALIBRATE: USE THE CABLE")
        d.close()
        app.processEvents()


class Board(State):
    """Attitudes without a time are sent at the moment when they arrive."""

    def packet(self, p, now=None):
        super().packet(p._replace(t=now) if isinstance(p, Att) and p.t is None else p, now)


class Shown(unittest.TestCase):
    def att(self, mode=1, **k):
        return Att(**{**dict(t=None, mode=mode, roll=0, pitch=0, yaw=0, turn=0, slip=0, gyro_yaw=k.get("yaw", 0)), **k})

    def test_late_data_is_not_new(self):
        s = State()
        for i in range(100):
            s.packet(self.att(t=i / 50), 10 + i / 50)
        self.assertEqual(s.view(12)[0], "OK")
        for i in range(100, 200):  # arrives in good time after each other, but more and more late
            s.packet(self.att(t=i / 50), 10 + i / 50 + (i - 99) * 0.01)
        self.assertEqual(s.view(10 + 199 / 50 + 1.0)[:2], ("NO DATA", None))
        s.packet(self.att(t=0.5), 20)  # the board has restarted
        self.assertEqual(s.view(20)[0], "OK")

    def test_silence_may_hide_a_new_start(self):
        s = State()
        s.packet(self.att(t=5, heading_valid=1), 10)
        epoch = s.epoch
        s.packet(self.att(t=5.5), 10.5)
        self.assertEqual(s.epoch, epoch)
        s.packet(self.att(t=7), 12)
        self.assertGreater(s.epoch, epoch)
        self.assertFalse(s.heading_known)

    def test_heading_correction_is_no_turn(self):
        """The filter finds north: its yaw jumps, while the gyro and the compass stand still."""
        s = Board()
        east = Mag(0, 1, 0, 0, 0, 1, -0.16, 0, -0.49)
        s.packet(self.att(yaw=0, gyro_yaw=0), 10)
        s.packet(east, 10)
        epoch = s.epoch
        for i in range(500):
            s.packet(self.att(yaw=90, gyro_yaw=0, heading_valid=1), 10.02 + i / 50)
            s.packet(east, 10.02 + i / 50)
            self.assertAlmostEqual(s.view(10.02 + i / 50)[2], 90)
        self.assertEqual((s.view(20)[1].gyro_yaw, s.epoch), (0, epoch))  # so the free gyro stands still
        self.assertTrue(s.heading_proved())
        self.assertEqual(s.alarms(now=20), [])

    def test_most_important_alarm_first(self):
        s = Board()
        s.packet(self.att(), 10)
        s.packet(Mag(0, 1, 0, 0, 0, 1, 0, 0.2, -0.4), 10)
        for axis in (1, 2):
            sample = [0, 0, 0, 0, 0, 2049]
            sample[axis] = 32000
            s.packet(Raw(0, 0, [tuple(sample)] * 8), 10)
        s.packet(self.att(tilt_sigma=5), 10.1)
        self.assertEqual(s.alarms(now=10.1),
                         ["HORIZON UNCERTAIN", "SENSOR OVERLOAD", "ROLL TOO FAST", "YAW TOO FAST"])

    def test_gps_modes_are_valid(self):
        for mode in (1, 3, 4):
            s = Board()
            s.packet(self.att(mode), 10)
            self.assertEqual(s.view(10)[0], "OK")

    def test_alarms(self):
        def health(t, **k):
            return Health(t, **{**dict.fromkeys(Health._fields[1:], 0), **k})
        mag = Mag(0, 1, 0, 0, 0, 1, 0, 0.2, -0.4)
        s = Board()
        self.assertEqual(s.alarms(now=0), [])
        s.packet(self.att(), 10)
        s.packet(mag, 10)
        s.packet(health(1, i2c_errors=7), 10)
        self.assertEqual(s.alarms(now=10), [], "faults from before the start are not news")
        s.packet(health(2, i2c_errors=7, gaps=1, restarts=1), 11)
        s.packet(self.att(tilt_sigma=5), 11)
        self.assertEqual(s.alarms(now=11), ["HORIZON UNCERTAIN", "SENSOR DATA LOST", "SENSOR RESTARTED"])
        s.packet(health(3, i2c_errors=7, gaps=1, restarts=1, vibration_g=0.5), 22)
        s.packet(self.att(), 22)
        self.assertEqual(s.alarms(now=22), ["HIGH VIBRATION", "COMPASS LOST"])
        s.packet(health(0.5), 22)  # the board has restarted and counts from zero
        s.packet(mag, 22)
        self.assertEqual(s.alarms(now=22), [])
        self.assertEqual(s.alarms(link_lost=3, now=22.1), ["LINK DATA LOST"])
        self.assertEqual(s.alarms(link_lost=0, now=22.1), ["LINK DATA LOST"])
        s.packet(self.att(2), 40)
        self.assertEqual(s.alarms(now=40), [])

    def test_doubtful_heading_warns(self):
        east = Mag(0, 1, 0, 0, 0, 1, -0.16, 0, -0.49)
        s = Board()
        s.packet(self.att(yaw=90), 10)
        s.packet(east, 10)
        self.assertEqual(s.alarms(now=10), [], "not proved yet is a status, not an alarm")
        self.assertFalse(s.heading_proved())
        s.packet(self.att(yaw=90, heading_valid=1), 11)
        s.packet(east, 11)
        self.assertEqual(s.alarms(now=11), [])
        self.assertTrue(s.heading_proved())
        s.packet(self.att(yaw=90, heading_valid=0), 12)
        s.packet(east, 12)
        self.assertEqual(s.alarms(now=12), ["HEADING UNCERTAIN"], "the filter gave its heading up")
        self.assertFalse(s.heading_proved())

    def test_disturbed_compass_warns(self):
        s = Board()
        for i in range(400):  # the filter holds 90 degrees while a magnet turns the compass to north
            s.packet(self.att(yaw=90, heading_valid=1), 10 + i / 80)
            s.packet(Mag(0, 1, 0, 0, 0, 1, *((-0.16, 0) if i < 80 else (0, 0.16)), -0.49), 10 + i / 80)
            if i == 79:
                self.assertEqual(s.alarms(now=11), [])
        self.assertEqual(s.alarms(now=15), ["HEADING UNCERTAIN"], "so soon after the start nobody knows which is right")
        self.assertFalse(s.heading_proved())

    def straight(self, s, start, seconds, error):
        """Fly straight to the north while the compass shows `error` degrees. The largest heading error on the way."""
        x, y, worst = -0.16 * math.sin(math.radians(error)), 0.16 * math.cos(math.radians(error)), 0.0
        for i in range(int(seconds * 50)):
            now = start + i / 50
            s.packet(self.att(yaw=0, heading_valid=1), now)
            s.packet(Mag(0, 1, 0, 0, 0, 1, x, y, -0.45), now)
            worst = max(worst, abs((s.view(now)[2] + 180) % 360 - 180))
        return worst

    def test_gyro_carries_the_heading_past_a_disturbance(self):
        s = Board()
        self.assertLess(self.straight(s, 0, 40, 0), 0.1)
        self.assertLess(self.straight(s, 40, 40, 50), 2)
        self.assertIn("COMPASS DISTURBED", s.alarms(now=80))
        self.assertLess(self.straight(s, 80, 20, 0), 2)
        self.assertEqual(s.alarms(now=100), [])

    def test_field_almost_straight_down_gives_no_heading(self):
        """A bad calibration or a magnet leaves 0.016 gauss level, about as much as the noise (seen 2026-12-24)."""
        s, rng, seen = Board(), random.Random(1), set()
        for i in range(30 * 80):
            now = 10 + i / 80
            s.packet(self.att(), now)
            s.packet(Mag(0, 1, 0, 0, 0, 1, rng.gauss(0, 0.004), 0.018 + rng.gauss(0, 0.004), -0.215), now)
            self.assertIsNone(s.view(now)[2])
            seen.add(tuple(s.alarms(now=now)))
        self.assertEqual(seen, {(), ("COMPASS DISTURBED",)}, "it answers, so it is not lost")
        self.assertEqual(s.alarms(now=now + 0.1), ["COMPASS DISTURBED"])

    def test_compass_wins_over_the_gyro_in_long_turns(self):
        s, worst = Board(), 0.0
        for i in range(120 * 50):  # circling; the gyro shows 1.5 % too little
            now, true = i / 50, 30 * i / 50
            x, y = math.sin(math.radians(true)), math.cos(math.radians(true))
            s.packet(self.att(yaw=true * 0.985 % 360), now)
            s.packet(Mag(0, 1, 0, 0, 0, 1, -0.16 * x, 0.16 * y, -0.45), now)
            worst = max(worst, abs((s.view(now)[2] - true + 180) % 360 - 180))
        self.assertLess(worst, 5)

    def test_lasting_change_is_followed_slowly(self):
        s = Board()
        self.straight(s, 0, 40, 0)
        self.straight(s, 40, 160, 50)  # the gyro cannot be right for ever
        self.assertAlmostEqual(s.view(200)[2], 50, delta=2)
        self.assertIn("HEADING UNCERTAIN", s.alarms(now=200))

    def test_uncalibrated_compass_has_its_own_text(self):
        s = Board()
        for valid in (1, 0):
            s.packet(self.att(yaw=0, heading_valid=valid), 10)
            s.packet(Mag(0, 1, 0, 0, 0, 0, -0.16, 0, -0.49), 10)
        self.assertEqual(s.alarms(now=10), [])

    def test_never_shows_old_or_invalid_attitude(self):
        s = Board()
        self.assertEqual(s.view(0)[:2], ("NO DATA", None))
        s.packet(self.att(), 10)
        self.assertEqual(s.view(10.1)[0], "OK")
        self.assertEqual(s.view(10.21)[:2], ("NO DATA", None))
        for mode, text in ((0, "ALIGN"), (2, "FAIL"), (9, "FAIL")):
            s.packet(self.att(mode), 11)
            self.assertEqual(s.view(11)[:3], (text, None, None))

    def test_heading(self):
        self.assertAlmostEqual(heading((0, 0, 1), (0, 0.16, -0.49)), 0)
        self.assertAlmostEqual(heading((0, 0, 1), (-0.16, 0, -0.49)), 90)

    def test_heading_follows_gyro_and_expires(self):
        s = Board()
        s.packet(self.att(yaw=20), 1)
        s.packet(Mag(0, 1, 0, 0, 0, 1, -0.16, 0, -0.49), 1)
        self.assertAlmostEqual(s.view(1)[2], 90)
        s.packet(self.att(yaw=30), 1.1)
        self.assertAlmostEqual(s.view(1.1)[2], 100)
        s.packet(self.att(yaw=30), 3)
        self.assertIsNone(s.view(3)[2])

    def test_level_button(self):
        s = Board()
        self.assertEqual(s.set_level(0), "LEVEL: NO ATTITUDE")
        for i in range(60):  # skew on the table
            s.packet(self.att(t=i / 50, roll=-2.2, pitch=-9.8, slip=-0.0378), i / 50)
        self.assertIsNone(s.set_level(1.18))
        shown = s.view(1.18)[1]
        for v in (shown.roll, shown.pitch, shown.slip):
            self.assertAlmostEqual(v, 0, delta=0.001)
        for i in range(60, 120):  # being moved
            s.packet(self.att(t=i / 50, roll=i / 50), i / 50)
        self.assertEqual(s.set_level(2.38), "LEVEL: HOLD STILL")
        self.assertAlmostEqual(s.level[1], -9.8)  # the old one stays
        for i in range(120, 180):
            s.packet(self.att(t=i / 50, pitch=20), i / 50)
        self.assertEqual(s.set_level(3.58), "LEVEL: MORE THAN 15°")
        for turn, sigma, text in ((2.2, 0, "LEVEL: HOLD STILL"), (0, 6, "LEVEL: HORIZON UNCERTAIN")):
            s = Board()
            for i in range(60):  # a steady turn, or a filter in doubt
                s.packet(self.att(t=i / 50, roll=12, turn=turn, tilt_sigma=sigma), i / 50)
            self.assertEqual(s.set_level(1.18), text)

    def test_level_is_a_rotation(self):
        def down(roll, pitch):
            r, p = math.radians(roll), math.radians(pitch)
            return [-math.sin(p), math.cos(p) * math.sin(r), math.cos(p) * math.cos(r)]
        # Sensor mounted nose down 10 degrees: aircraft banked 60 degrees, level nose
        d, a = down(60, 0), math.radians(-10)
        sensor = [math.cos(a) * d[0] - math.sin(a) * d[2], d[1], math.sin(a) * d[0] + math.cos(a) * d[2]]
        att = self.att(roll=math.degrees(math.atan2(sensor[1], sensor[2])), pitch=math.degrees(-math.asin(sensor[0])))
        shown = level_attitude(att, (0.0, -10.0))
        self.assertAlmostEqual(shown.roll, 60)
        self.assertAlmostEqual(shown.pitch, 0)

    def test_level_corrects_the_heading_too(self):
        """The sensor is mounted askew. The aircraft tips to the side and up, and its nose points the same way."""
        def body(roll, pitch, yaw):  # rows: north, east, down
            angles = [math.radians(x) for x in (roll, pitch, yaw)]
            (a, b), (c, d), (e, f) = ((math.cos(x), math.sin(x)) for x in angles)
            return ((c * e, b * d * e - a * f, a * d * e + b * f), (c * f, b * d * f + a * e, a * d * f - b * e),
                    (-d, b * c, a * c))
        mount = body(8, -10, 0)
        for roll, pitch, yaw in ((0, 0, 70), (20, 0, 70), (-20, 5, 70), (60, -10, 300)):
            m = [[sum(a * b for a, b in zip(row, col, strict=True)) for col in zip(*mount, strict=True)]
                 for row in body(roll, pitch, yaw)]
            sensor = self.att(roll=math.degrees(math.atan2(m[2][1], m[2][2])), pitch=math.degrees(-math.asin(m[2][0])),
                              yaw=math.degrees(math.atan2(m[1][0], m[0][0])) % 360)
            shown = level_attitude(sensor, (8, -10))
            for name, want in (("roll", roll), ("pitch", pitch), ("yaw", yaw), ("gyro_yaw", yaw)):
                self.assertAlmostEqual(getattr(shown, name), want, msg=f"{name} at {roll, pitch, yaw}")

    def test_heading_sync(self):
        s = Board()
        s.packet(self.att(yaw=20), 1)
        s.packet(Mag(0, 1, 0, 0, 0, 1, -0.16, 0, -0.49), 1)  # compass says 90
        s.heading_sync = 90.0
        self.assertAlmostEqual(s.view(1)[2], 180)
        self.assertAlmostEqual(s.compass(1), 90)
        s.packet(self.att(yaw=30), 1.1)  # turned 10 degrees right
        self.assertAlmostEqual(s.view(1.1)[2], 190)
        self.assertIsNone(s.compass(3))

    def test_heading_gyro(self):
        d = HeadingGyro()
        self.assertEqual(d.heading(10, 0, 95), 95)
        self.assertIsNone(d.heading(10, 0, None))  # no compass
        d.toggle(10, 0, 95)
        self.assertEqual(d.heading(30, 0, None), 115)  # free: gyro only
        d.turn(-5)
        self.assertEqual(d.heading(30, 0, 200), 110)
        self.assertIsNone(d.heading(None, 0, 200))  # no attitude
        self.assertIsNone(d.heading(0, 1, 200))  # realigned: must be set again
        d.align(0, 1, 200)
        self.assertEqual(d.heading(0, 1, None), 200)

    def test_needle_and_ball(self):
        self.assertEqual(classic_panel.needle_angle(3), classic_panel.MARK_ANGLE)  # standard rate, on the mark
        self.assertEqual(classic_panel.needle_angle(-3), -classic_panel.MARK_ANGLE)
        self.assertEqual(classic_panel.needle_angle(50), classic_panel.MAX_ANGLE)
        self.assertGreater(classic_panel.ball_offset(0.05), 0)  # same side as in the other styles
        self.assertEqual(classic_panel.ball_offset(-9), -classic_panel.BALL_MAX)

    def test_classic_horizon(self):
        QApplication.instance() or QApplication([])

        def picture(att):
            im = QImage(400, 400, QImage.Format.Format_RGB32)
            im.fill(0)
            g = QPainter(im)
            g.translate(200, 200)
            classic_panel.attitude(g, att, "FAIL")
            g.end()
            return lambda x, y: im.pixelColor(200 + x, 200 + y)
        sky, ground = classic_panel.SKY, classic_panel.GROUND
        level = picture(self.att())
        self.assertEqual((level(65, -11), level(-50, 9)), (sky, ground))
        up = picture(self.att(pitch=12))
        self.assertEqual((up(65, 14), up(-65, 14)), (sky, sky))
        right = picture(self.att(roll=30))  # right bank: the horizon is high on the right side
        self.assertEqual((right(60, -20), right(-60, 20)), (ground, sky))
        gone = picture(None)
        for x in range(-130, 131, 5):
            for y in range(-100, 131, 5):
                self.assertNotIn(gone(x, y), (sky, ground, classic_panel.SKY_RING, classic_panel.GROUND_RING))

    def test_soft_keys(self):
        self.assertEqual(soft_keys.key_at(5, 750, pfd_full.KEYS, pfd_full.W, pfd_full.KEYS_Y), "BUG SYNC")
        self.assertEqual(soft_keys.key_at(1020, 750, pfd_full.KEYS, pfd_full.W, pfd_full.KEYS_Y), "SETTINGS")
        for x, y in ((5, 700), (600, 750), (-1, 750), (1024, 750)):  # above, empty key, outside
            self.assertIsNone(soft_keys.key_at(x, y, pfd_full.KEYS, pfd_full.W, pfd_full.KEYS_Y))

    def test_level_and_gps_sim_in_every_style(self):
        QApplication.instance() or QApplication([])
        saved = {}
        store = SimpleNamespace(value=lambda k, default: saved.get(k, default), setValue=saved.__setitem__)
        with mock.patch.object(ahrs_display, "QSettings", return_value=store), \
                mock.patch("time.monotonic", return_value=100.0):  # not the user's settings, and no real time
            for style, keys in ahrs_display.KEYS.items():
                saved.clear()
                s = Board()
                d = ahrs_display.Display(s, SimpleNamespace(status=""))
                d.show_style(style)
                d.resize(1500, 1000)  # another shape than the picture, so there are borders
                now = 100.0
                for i in range(60):
                    s.packet(self.att(t=i / 50, roll=3, pitch=-4), now - 1.18 + i / 50)

                def click(name, d=d, keys=keys):
                    w, h = d.logical
                    k = min(d.width() / w, d.height() / h)
                    x, y = (keys.index(name) + 0.5) * w / len(keys), h - soft_keys.KEYS_H / 2
                    QTest.mouseClick(d, Qt.MouseButton.LeftButton, pos=QPoint(
                        round((d.width() - w * k) / 2 + x * k), round((d.height() - h * k) / 2 + y * k)))
                with self.subTest(style):
                    click("LEVEL")
                    self.assertAlmostEqual(s.view()[1].roll, 0, delta=0.01)
                    self.assertAlmostEqual(s.view()[1].pitch, 0, delta=0.01)
                    click("GPS SIM")
                    self.assertTrue(s.gps)
                    click("GPS SIM")
                    self.assertFalse(s.gps)

    def test_calibration_from_the_display(self):
        QApplication.instance() or QApplication([])
        store = SimpleNamespace(value=lambda k, default: default, setValue=lambda k, v: None)
        board = Calib(1, 1, [0.01] * 3, [1.0] * 3, [0.1] * 3, [1.0, 0, 0, 0, 1.0, 0, 0, 0, 1.0])
        with mock.patch.object(ahrs_display, "QSettings", return_value=store):
            s = Board()
            sinks = [s.packet]
            d = ahrs_display.Display(s, SimpleNamespace(status="", outbox=[]), sinks)
            dialog = Settings(d)
            next(b for b in dialog.findChildren(QPushButton) if b.text() == "Calibrate compass").click()
            window = d.calibration
            self.assertEqual(window.s.step, "mag")
            for f in tuple(sinks):
                f(board)
            self.assertEqual(window.s.board, board)  # it hears the board
            d.calibrate("accel")
            self.assertIs(d.calibration, window)  # only one at a time
            window.s.mag, window.s.spread, window.s.step = ([0.2] * 3, board.mag_matrix), 0.01, "done"
            window.on_save()
            self.assertEqual(len(d.source.outbox), 1)
            self.assertEqual(window.sent.acc_offset, window.s.result().acc_offset)
            self.assertAlmostEqual(window.sent.acc_offset[0], 0.01, places=6)  # the skipped part is kept
            window.s.board = window.sent
            window.refresh()
            self.assertIn("heading sync", window.detail.text())
            window.close()
            self.assertEqual((sinks, d.calibration), ([s.packet], None))

    @staticmethod
    def turned(s, error, start=0.0, seconds=60, rate=6.0, calibrated=1):
        """Turn level at a steady rate. error(heading) is what the compass shows wrong."""
        for i in range(int(seconds * 50)):
            now = start + i / 50
            yaw = rate * now % 360
            shown = math.radians(yaw + error(yaw))
            s.packet(Att(now, 1, 0, 0, yaw, rate, 0, 0.5, 1, 5.0, yaw), now)
            s.packet(Mag(now, 1, 0, 0, 0, calibrated, -0.15 * math.sin(shown), 0.15 * math.cos(shown), -0.43), now)
        return start + seconds

    def test_turning_too_fast(self):
        def after(axis, dps, count=8):
            s = Board()
            s.packet(self.att(), 10)
            s.packet(Mag(0, 1, 0, 0, 0, 1, 0, 0.2, -0.4), 10)
            sample = [0, 0, 0, 0, 0, 2049]
            sample[axis] = round(dps / GYRO_DPS)
            for i in range(count):  # one sample in each packet
                s.packet(Raw(i / 417, i, [tuple(sample)]), 10)
            return s.alarms(now=10)
        self.assertEqual(after(1, 390), [])
        self.assertEqual(after(1, 410), ["ROLL TOO FAST"])  # the sensor's Y arrow points forward
        self.assertEqual(after(0, -410), ["PITCH TOO FAST"])
        self.assertEqual(after(2, 410), ["YAW TOO FAST"])
        self.assertEqual(after(2, 450, count=2), [])  # a knock
        self.assertEqual(after(2, -505), ["SENSOR OVERLOAD", "YAW TOO FAST"])  # more than it can measure

    def test_compass_turns_with_the_gyro(self):
        def steel(yaw):
            return 9 * math.sin(math.radians(yaw))
        s = Board()
        now = self.turned(s, lambda yaw: 20)  # a fixed difference is only where the gyro started
        self.assertNotIn("COMPASS DISTURBED", s.alarms(now=now))
        s = Board()
        now = self.turned(s, lambda yaw: 3 * math.sin(math.radians(yaw)))  # a usable compass
        self.assertNotIn("COMPASS DISTURBED", s.alarms(now=now))
        s = Board()
        now = self.turned(s, steel)
        self.assertIn("COMPASS DISTURBED", s.alarms(now=now))
        self.assertFalse(s.heading_proved())
        now = self.turned(s, lambda yaw: 0, now, 150, rate=0.0)  # flying straight proves nothing
        self.assertIn("COMPASS DISTURBED", s.alarms(now=now))
        now = self.turned(s, lambda yaw: 0, now, 180)  # good turns do
        self.assertNotIn("COMPASS DISTURBED", s.alarms(now=now))
        s = Board()
        now = self.turned(s, steel, calibrated=0)  # HDG NOT CALIBRATED says it already
        self.assertNotIn("COMPASS DISTURBED", s.alarms(now=now))

    def test_unusual_attitude(self):
        for roll, pitch in ((0, 31), (0, -21), (66, 0), (-66, 0)):
            self.assertTrue(pfd_full.unusual(roll, pitch))
        self.assertFalse(pfd_full.unusual(-65, 30))
        self.assertFalse(pfd_full.unusual(65, -20))

    def test_no_gps_values_without_gps(self):
        s = Board()
        s.packet(self.att(), 1)
        self.assertEqual(s.view(1)[3:], (None, None))


def nav(t, valid=1, north=30.0, east=40.0, down=-2.54, lat=58.0):
    return Nav(t, valid, lat, 16.0, 304.8, north, east, down, 3.0)


class Garbage(unittest.TestCase):
    def test_only_the_window_clears_objects(self):
        app = QApplication.instance() or QApplication([])
        self.addCleanup(gc.enable)
        collect_in_this_thread(app)
        self.assertFalse(gc.isenabled(), "the reader's thread must not clear what the window draws with")


class RealGps(unittest.TestCase):
    def test_values(self):
        s = Board()
        s.packet(Att(5, 3, 0, 0, 0, 0, 0), 1)
        s.packet(nav(5), 1)
        self.assertAlmostEqual(s.view(1)[3], 50 / 0.514444, 3)
        self.assertAlmostEqual(s.view(1)[4], 1000)
        real = s.navigation()
        self.assertAlmostEqual(real.track, 53.13, 2)
        self.assertAlmostEqual(real.vs_fpm, 500)
        s.packet(nav(5.1, north=0.1, east=0), 1.1)
        self.assertIsNone(real.track)  # standing: the direction means nothing

    def test_wind_and_airspeed(self):
        s = Board()
        s.packet(Att(5, 3, 0, 0, 0, 0, 0), 1)
        s.packet(nav(5)._replace(air_valid=1, wind_north=0.0, wind_east=6.0, airspeed=40.0), 1)
        real = s.navigation()
        self.assertEqual(gps_nav.wind_text(real), "270°/12 KT")
        self.assertEqual(gps_nav.airspeed_text(real), "78 KT")
        s.packet(nav(5.1)._replace(air_valid=1, wind_north=-6.0, wind_east=0.1, airspeed=40.0), 1.1)
        self.assertEqual(gps_nav.wind_text(real), "360°/12 KT")
        s.packet(nav(5.2)._replace(air_valid=1, wind_north=-1.0, airspeed=40.0), 1.2)
        self.assertEqual(gps_nav.wind_text(real), "< 5 KT")
        s.packet(nav(5.3)._replace(wind_north=6.0, airspeed=40.0), 1.3)  # the filter does not vouch for them
        self.assertEqual((gps_nav.wind_text(real), gps_nav.airspeed_text(real)), ("---", "---"))

    def test_old_or_invalid_values_are_not_shown(self):
        s = Board()
        s.packet(Att(5, 3, 0, 0, 0, 0, 0), 1)
        s.packet(nav(5), 1)
        s.packet(Att(5.6, 3, 0, 0, 0, 0, 0), 1.6)  # attitudes go on, positions do not
        self.assertEqual(s.view(1.6)[3:], (None, None))
        s.packet(nav(5.6), 1.6)
        self.assertIsNotNone(s.view(1.6)[3])
        s.packet(nav(5.6, valid=0), 1.6)
        self.assertEqual(s.view(1.6)[3:], (None, None))
        self.assertIsNone(s.navigation())

    def test_simulator_hides_the_real_one(self):
        s = Board()
        s.packet(Att(5, 3, 0, 0, 0, 0, 0), 1)
        s.packet(nav(5), 1)
        s.simulate_gps(True)
        self.assertEqual(s.view(1)[3:], (110, 3000))
        s.simulate_gps(False)
        self.assertAlmostEqual(s.view(1)[4], 1000)

    def test_loss_is_told(self):
        s = Board()
        s.packet(Att(5, 1, 0, 0, 0, 0, 0), 1)
        s.packet(Att(5.02, 3, 0, 0, 0, 0, 0), 1.02)
        self.assertNotIn("GPS LOST", s.alarms(now=1.02))
        s.packet(Att(5.04, 4, 0, 0, 0, 0, 0), 1.04)
        self.assertIn("GPS LOST", s.alarms(now=1.04))

    def test_satellites(self):
        s = Board()
        s.packet(Att(5, 1, 0, 0, 0, 0, 0), 1)
        self.assertIsNone(s.satellites())
        fix = Gnss(5, 1, 0, 0, 4, 0, *[0.0] * 10)
        s.packet(fix, 1)
        self.assertEqual(s.satellites(), 4)
        s.packet(fix._replace(ok=0), 1)
        self.assertIsNone(s.satellites())

    def test_impossible_position_is_dropped(self):
        d = Decoder()
        self.assertEqual(list(d.feed(frame(NAV, 1, struct.pack("<B2i5fB3f", 1, 910000000, *[0] * 10)))), [])
        self.assertEqual(d.bad, 1)

    def test_drawing(self):
        d = ahrs_display.Display(Board(), type("Source", (), {"status": "", "can_send": True})())
        now = time.monotonic()
        d.state.packet(Att(5, 3, 0, 0, 0, 0, 0), now)
        for north in (30.0, 0.0):
            d.state.packet(nav(5, north=north, east=0), now)
            for style in ahrs_display.STYLES:
                d.show_style(style)
                d.grab()


class SimulatedGps(unittest.TestCase):
    def fly(self, seconds, roll=0.0, pitch=0.0, yaw_rate=0.0, level=(0.0, 0.0)):
        """50 Hz; the first attitude (level) becomes straight and level."""
        att = Att(0, 1, level[0], level[1], 0, 0, 0)
        s = GpsSim()
        s.step(att._replace(t=-0.02))
        for i in range(seconds * 50 + 1):
            self.shown = s.step(att._replace(t=i / 50, roll=level[0] + roll, pitch=level[1] + pitch,
                                             gyro_yaw=yaw_rate * i / 50 % 360))
        return s

    def test_level_flight(self):
        s = self.fly(600, level=(-4, 2))  # a skew bench sensor still flies straight
        self.assertAlmostEqual(s.track, 270)
        self.assertAlmostEqual(s.alt_ft, 3000)
        self.assertAlmostEqual(s.speed_kt, 110)
        miles, back = distance_bearing(s.lat, s.lon, *ESSP[:2])
        self.assertAlmostEqual(miles, 110 / 6, delta=0.05)
        self.assertAlmostEqual(back, 90, delta=0.2)
        self.assertEqual((self.shown.roll, self.shown.pitch), (-4, 2), "the horizon stays real")

    def test_turns(self):
        right = self.fly(10, roll=16.8)  # standard rate at 110 kt
        self.assertAlmostEqual(right.track, 300, delta=0.5)
        self.assertAlmostEqual(self.shown.turn, 3, delta=0.05)
        self.assertAlmostEqual(self.fly(10, roll=-16.8).track, 240, delta=0.5)
        self.assertAlmostEqual(self.fly(100, yaw_rate=9).track, 90, delta=0.01)  # turned by hand

    def test_climb_descent_and_ground(self):
        up = self.fly(60, pitch=5)
        self.assertGreater(up.alt_ft, 3500)
        self.assertLess(up.speed_kt, 100)
        down = self.fly(30, pitch=-5)
        self.assertLess(down.alt_ft, 2600)
        self.assertGreater(down.speed_kt, 115)
        self.assertEqual(self.fly(900, pitch=-10).alt_ft, ESSP[2])

    def test_on_and_off(self):
        early = State()
        early.simulate_gps(True)  # before the sensor has answered
        early.packet(Att(1, 1, 3, 1, 50, 0, 0), 1)
        self.assertEqual((early.view(1)[1].roll, early.view(1)[1].pitch), (3, 1))
        s = State()
        att = Att(1, 1, 3, 1, 50, 0, 0)
        s.packet(att, 1)
        s.simulate_gps(True)
        s.packet(att._replace(t=1.02), 1.02)
        status, shown, hdg, speed, alt = s.view(1.02)
        self.assertEqual((status, shown.roll, hdg, speed, alt), ("OK", 3, 270, 110, 3000))
        self.assertEqual(s.view(1.5)[:2], ("NO DATA", None))  # simulator never hides a dead sensor
        s.packet(att._replace(t=1.04, mode=2), 1.04)
        self.assertEqual(s.view(1.04)[:3], ("FAIL", None, None))
        s.packet(att._replace(t=1.06), 1.06)
        s.simulate_gps(False)
        self.assertEqual(s.view(1.06)[1:], (att._replace(t=1.06), None, None, None))

    def test_position_text(self):
        self.assertEqual(pfd_full.angle(58.5863, 2, "NS"), "N58°35.18'")
        self.assertEqual(pfd_full.angle(-0.99999, 3, "EW"), "W001°00.00'")


if __name__ == "__main__":
    unittest.main()

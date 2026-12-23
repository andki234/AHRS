# SPDX-License-Identifier: GPL-3.0-or-later
"""Run: .venv/Scripts/python -m unittest discover -s display"""
import struct
import unittest

import pfd_full
from ahrs_display import State
from heading_gyro import HeadingGyro
from ahrs_link import ATT, HEADER, MAG, RAW, Att, Decoder, Mag, Raw, crc16, heading


def frame(kind, seq, body):
    p = HEADER.pack(2, kind, seq, 5_000_000) + body
    p += crc16(p).to_bytes(2, "little")
    return b"".join(bytes([len(b) + 1]) + b for b in p.split(b"\0")) + b"\0"


ATT_BODY = struct.pack("<B5f", 1, 10, -5, 90, 3, 0.1)


class Link(unittest.TestCase):
    def test_packets_in_any_chunks(self):
        data = (frame(ATT, 1, ATT_BODY) + frame(RAW, 2, struct.pack("<IB6h", 7, 1, 1, 0, 3, 4, 5, -6))
                + frame(MAG, 3, struct.pack("<B3fB3f", 1, 0.1, 0, -0.4, 0, 0.1, 0, -0.4)))
        d, out = Decoder(), []
        for i in range(0, len(data), 5):
            out += d.feed(data[i : i + 5])
        self.assertEqual([type(p) for p in out], [Att, Raw, Mag])
        self.assertEqual((out[0].roll, out[0].pitch, out[1].samples), (10, -5, [(1, 0, 3, 4, 5, -6)]))
        self.assertEqual((d.bad, d.lost), (0, 0))

    def test_damage_is_dropped(self):
        good = frame(ATT, 1, ATT_BODY)
        for i in range(len(good) - 1):
            broken = bytearray(good)
            broken[i] ^= 0x41
            self.assertEqual(list(Decoder().feed(bytes(broken))), [], i)

    def test_lost_packets_counted(self):
        d = Decoder()
        list(d.feed(frame(ATT, 65535, ATT_BODY) + frame(ATT, 2, ATT_BODY)))
        self.assertEqual(d.lost, 2)


class Shown(unittest.TestCase):
    def att(self, mode=1, **k):
        return Att(**{**dict(t=0, mode=mode, roll=0, pitch=0, yaw=0, turn=0, slip=0), **k})

    def test_never_shows_old_or_invalid_attitude(self):
        s = State()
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
        s = State()
        s.packet(self.att(yaw=20), 1)
        s.packet(Mag(0, 1, 0, 0, 0, 1, -0.16, 0, -0.49), 1)
        self.assertAlmostEqual(s.view(1)[2], 90)
        s.packet(self.att(yaw=30), 1.1)
        self.assertAlmostEqual(s.view(1.1)[2], 100)
        s.packet(self.att(yaw=30), 3)
        self.assertIsNone(s.view(3)[2])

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

    def test_soft_keys(self):
        self.assertEqual(pfd_full.key_at(5, 750), "HDG SYNC")
        self.assertEqual(pfd_full.key_at(1020, 750), "SETTINGS")
        for x, y in ((5, 700), (400, 750), (-1, 750), (1024, 750)):  # above, empty key, outside
            self.assertIsNone(pfd_full.key_at(x, y))

    def test_unusual_attitude(self):
        for roll, pitch in ((0, 31), (0, -21), (66, 0), (-66, 0)):
            self.assertTrue(pfd_full.unusual(roll, pitch))
        self.assertFalse(pfd_full.unusual(-65, 30))
        self.assertFalse(pfd_full.unusual(65, -20))

    def test_no_gps_values_without_gps(self):
        s = State()
        s.packet(self.att(), 1)
        self.assertEqual(s.view(1)[3:], (None, None))


if __name__ == "__main__":
    unittest.main()

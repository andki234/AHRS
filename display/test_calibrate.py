# SPDX-License-Identifier: GPL-3.0-or-later
"""Run: .venv/Scripts/python -m unittest discover -s display"""
import math
import random
import unittest

import calib_math as cm
from ahrs_link import ACC_G, CALIB, Calib, Decoder, Mag, Raw, encode, pack_calib
from calibrate import Session

ACC_O, ACC_S = (0.02, -0.018, 0.03), (1.01, 0.992, 1.005)
MAG_O = (0.4, -0.35, 0.1)
MAG_M = ((1.08, 0.04, -0.02), (0.04, 0.94, 0.03), (-0.02, 0.03, 1.02))


def unit(rng):
    v = [rng.gauss(0, 1) for _ in range(3)]
    n = math.hypot(*v)
    return [x / n for x in v]


def raw_acc(true):
    return [t / s + o for t, s, o in zip(true, ACC_S, ACC_O, strict=True)]


def raw_mag(true):
    return [sum(m * t for m, t in zip(row, true, strict=True)) + o for row, o in zip(MAG_M, MAG_O, strict=True)]


def rest(session, true, rng):
    """Two and a bit seconds lying still, then a movement."""
    a = raw_acc(true)
    for n in range(230):
        still = n < 215
        session.packet(Raw(0, 0, [tuple(rng.gauss(20 if still else rng.uniform(-3000, 3000), 5) for _ in range(3))
                                  + tuple(round(v / ACC_G + rng.gauss(0, 6)) for v in a) for _ in range(4)]))


def tilted(x, y, z):
    n = math.hypot(x, y, z)
    return [x / n, y / n, z / n]


SIX = [tilted(0.1, -0.05, 1), tilted(0.05, 0.12, -1), tilted(1, 0.1, 0.08), tilted(-1, 0.02, 0.15),
       tilted(0.1, 1, -0.1), tilted(0.03, -1, 0.12)]
LEAN = [tilted(1, 0.2, 1), tilted(-0.3, -1, 1)]


class Calibration(unittest.TestCase):
    def test_accel_fit_is_exact_when_not_upright(self):
        o, s = cm.fit_accel([raw_acc(p) for p in SIX])
        for a, b in zip(o + s, ACC_O + ACC_S, strict=True):
            self.assertAlmostEqual(a, b, places=4)

    def test_mag_fit(self):
        rng = random.Random(1)
        pts = [[v + rng.gauss(0, 0.003) for v in raw_mag([0.5 * x for x in unit(rng)])] for _ in range(500)]
        o, m, spread = cm.fit_mag(pts)
        self.assertLess(spread, 0.02)
        worst = 0
        for _ in range(200):
            u = unit(rng)
            c = cm.apply_mag(o, m, raw_mag([0.5 * x for x in u]))
            dot = sum(a * b for a, b in zip(u, c, strict=True))
            worst = max(worst, math.degrees(math.acos(min(1, dot / math.hypot(*c)))))
        self.assertLess(worst, 1.0)

    def test_whole_session(self):
        rng, s = random.Random(2), Session()
        for p in SIX:
            rest(s, p, rng)
        self.assertEqual(s.step, "check", s.message)
        for p in LEAN:
            rest(s, p, rng)
        self.assertEqual(s.step, "mag", s.message)
        self.assertLess(s.accel_error, 0.003)
        for _ in range(3000):
            if s.step == "mag":
                s.packet(Mag(0, 1, *raw_mag([0.5 * x for x in unit(rng)]), 0, 0, 0, 0))
        self.assertEqual(s.step, "done", s.message)
        c = s.result()
        self.assertEqual((c.acc_ok, c.mag_ok), (1, 1))
        self.assertEqual(list(Decoder().feed(encode(CALIB, pack_calib(c)))), [c])

    def test_held_in_a_shaky_hand(self):
        rng, s = random.Random(6), Session()
        for p in SIX + LEAN:
            for n in range(260):
                shake = 0.012 * math.sin(n / 4)
                a = raw_acc([v + shake for v in p])
                g = tuple(round(3 / 0.0175 * math.sin(n / 5 + i) + (6000 if n > 245 else 0)) for i in range(3))
                s.packet(Raw(0, 0, [g + tuple(round(v / ACC_G + rng.gauss(0, 8)) for v in a)] * 4))
        self.assertEqual(s.step, "mag", (s.message, s.sides, s.live))
        self.assertLess(s.accel_error, 0.01)

    def test_moving_is_never_captured(self):
        s = Session()
        for n in range(600):
            t = n / 100
            a = raw_acc(tilted(math.sin(t), 0.1, math.cos(t)))
            s.packet(Raw(0, 0, [(0, 3300, 0) + tuple(round(v / ACC_G) for v in a)] * 4))
        self.assertEqual(s.sides, {})

    def test_mag_refused_when_field_is_uneven(self):
        rng, s = random.Random(4), Session()
        s.step = "mag"
        for _ in range(1500):
            u = unit(rng)
            s.packet(Mag(0, 1, *raw_mag([(0.5 + 0.3 * rng.random()) * x for x in u]), 0, 0, 0, 0))
        self.assertEqual(s.step, "mag")
        self.assertIsNone(s.mag)

    def test_mag_waits_for_all_directions(self):
        rng, s = random.Random(5), Session()
        s.step = "mag"
        for _ in range(3000):
            u = unit(rng)
            u[2] = 0.1 * u[2]  # only turned flat on the table
            s.packet(Mag(0, 1, *raw_mag([0.5 * x for x in u]), 0, 0, 0, 0))
        self.assertEqual(s.step, "mag")

    def test_skipped_part_is_kept(self):
        s = Session()
        s.board = Calib(1, 0, (0.01, 0, 0), (1, 1, 1), (0, 0, 0), (1, 0, 0, 0, 1, 0, 0, 0, 1))
        s.mag = ([0.1, 0, 0], [1, 0, 0, 0, 1, 0, 0, 0, 1])
        self.assertAlmostEqual(s.result().acc_offset[0], 0.01)
        self.assertEqual(s.result().mag_ok, 1)


if __name__ == "__main__":
    unittest.main()

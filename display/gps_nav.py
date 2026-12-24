# SPDX-License-Identifier: GPL-3.0-or-later
"""Real position and velocity from the board, in the units of the display. Has the same values as gps_sim.GpsSim."""
import math
from collections import deque

from gps_sim import FT, KT

MIN_TRACK_KT = 3.0  # slower than this, the direction of the velocity is mostly noise
TREND_TAU_S = 2.0


class GpsNav:
    def __init__(self):
        self.last = None  # ahrs_link.Nav
        self.trail = deque(maxlen=1800)  # one point per second
        self.trail_t = -1e9
        self._clear()

    def _clear(self):
        self.lat = self.lon = self.speed_kt = self.alt_ft = self.sigma = None
        self.track = None  # true, not magnetic; None when standing
        self.vs_fpm = self.accel_kt_s = 0.0

    def update(self, nav):
        old, self.last = self.last, nav
        if old and nav.t < old.t:  # the board has started again
            old, self.trail_t = None, -1e9
        if not nav.valid:
            self._clear()
            return
        speed = math.hypot(nav.north, nav.east) / KT
        dt = nav.t - old.t if old and old.valid else 0.0
        if 0 < dt < 1:
            self.accel_kt_s += ((speed - self.speed_kt) / dt - self.accel_kt_s) * min(1.0, dt / TREND_TAU_S)
        self.lat, self.lon, self.sigma = nav.lat, nav.lon, nav.sigma
        self.speed_kt, self.alt_ft, self.vs_fpm = speed, nav.alt / FT, -nav.down / FT * 60
        self.track = math.degrees(math.atan2(nav.east, nav.north)) % 360 if speed >= MIN_TRACK_KT else None
        if nav.t - self.trail_t >= 1:
            self.trail_t = nav.t
            self.trail.append((nav.lat, nav.lon))

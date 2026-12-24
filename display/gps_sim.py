# SPDX-License-Identifier: GPL-3.0-or-later
"""Simulated GPS for the bench: a small flight model steered by the real sensor.

Tilt left or right to turn, nose up or down to climb or descend, or simply rotate the sensor.
No wind and no magnetic variation, so heading and track are the same.
Never real data: everything shown from here must be marked as simulated."""
import math
from collections import deque

ESSP = (58.5863, 16.2506, 32.0)  # Norrkoping: latitude, longitude, elevation in ft
SPEED_KT, ALT_FT, HEADING = 110.0, 3000.0, 270.0
KT, FT = 0.514444, 0.3048        # m/s, m
G = 9.80665
M_PER_DEG = 111195.0             # along a meridian, spherical earth
LEVEL_MAX = 15.0                 # a sensor lying this skew at the start still counts as level


def wrap180(a):
    return (a + 180) % 360 - 180


def distance_bearing(lat, lon, to_lat, to_lon):
    """Nautical miles and degrees, flat earth: good enough within a few hundred miles."""
    north = (to_lat - lat) * M_PER_DEG
    east = wrap180(to_lon - lon) * M_PER_DEG * math.cos(math.radians((lat + to_lat) / 2))
    return math.hypot(north, east) / 1852, math.degrees(math.atan2(east, north)) % 360


class GpsSim:
    tas_kt = wind_kt = wind_from = None  # there is no wind here to show

    def __init__(self):
        self.lat, self.lon = ESSP[:2]
        self.speed_kt, self.alt_ft, self.track = SPEED_KT, ALT_FT, HEADING
        self.vs_fpm = self.turn = self.accel_kt_s = 0.0
        self.trail = deque([(self.lat, self.lon)], maxlen=1800)  # one point per second
        self.trail_age = 0.0
        self.last = None
        self.level_roll = self.level_pitch = None

    def restart(self):
        """The board's yaw starts again from zero; keep flying."""
        self.last = None

    def relevel(self):
        """The next attitude flies straight and level."""
        self.level_roll = None

    def step(self, att):
        """Move to the time of this attitude and return the attitude to show: only heading and turn rate are made up."""
        if self.level_roll is None:  # this attitude flies straight and level
            near = abs(att.roll) <= LEVEL_MAX and abs(att.pitch) <= LEVEL_MAX
            self.level_roll, self.level_pitch = (att.roll, att.pitch) if near else (0.0, 0.0)
        roll, pitch = wrap180(att.roll - self.level_roll), max(-90.0, min(90.0, att.pitch - self.level_pitch))
        dt = att.t - self.last.t if self.last else 0.0
        if 0 < dt < 0.5:
            self._fly(roll, math.radians(pitch), wrap180(att.gyro_yaw - self.last.gyro_yaw), dt)
        self.last = att
        return att._replace(yaw=self.track, gyro_yaw=self.track, turn=self.turn)

    def _fly(self, roll, pitch, yaw_change, dt):
        v = self.speed_kt * KT
        bank = math.radians(max(-60.0, min(60.0, roll)))
        # On the bench a tilted sensor does not turn by itself, so the turn is calculated and hand rotation added
        turn = math.degrees(G * math.tan(bank) / v) + yaw_change / dt
        self.turn += (turn - self.turn) * min(1.0, dt / 0.3)
        self.track = (self.track + math.degrees(G * math.tan(bank) / v) * dt + yaw_change) % 360
        # Nose up costs speed, nose down gives speed
        want = max(60.0, min(160.0, SPEED_KT - 3 * math.degrees(pitch)))
        self.accel_kt_s = (want - self.speed_kt) / 8
        self.speed_kt += self.accel_kt_s * dt
        self.vs_fpm += (v * math.sin(pitch) / FT * 60 - self.vs_fpm) * min(1.0, dt / 1.0)
        self.alt_ft += self.vs_fpm / 60 * dt
        if self.alt_ft <= ESSP[2]:  # flat ground everywhere
            self.alt_ft, self.vs_fpm = ESSP[2], max(0.0, self.vs_fpm)
        t = math.radians(self.track)
        self.lat += v * math.cos(t) * dt / M_PER_DEG
        self.lon += v * math.sin(t) * dt / (M_PER_DEG * math.cos(math.radians(self.lat)))
        self.trail_age += dt
        if self.trail_age >= 1:
            self.trail_age = 0.0
            self.trail.append((self.lat, self.lon))

# SPDX-License-Identifier: GPL-3.0-or-later
"""Made-up flight for looking at the display without hardware: ahrs_display.py --sim"""
import math
import threading
import time

from ahrs_link import Att
from state import RUNNING


class DemoFlight(threading.Thread):
    """Takes the place of ahrs_link.Reader."""

    def __init__(self, state):
        super().__init__(daemon=True)
        self.state, self.status = state, "simulation"
        self.simulated = True

    def run(self):
        t0, yaw = time.monotonic(), 180.0
        while True:
            t = time.monotonic() - t0
            roll = 25 * math.sin(t / 4)
            turn = roll / 7
            yaw = (yaw + turn * 0.02) % 360
            self.state.packet(Att(t, RUNNING, roll, 6 * math.sin(t / 5), yaw, turn, 0.05 * math.sin(t / 2),
                                  gyro_yaw=yaw))
            with self.state.lock:
                self.state.offset, self.state.mag_time = 0.0, time.monotonic()
                self.state.speed_kt, self.state.alt_ft = 113 + 8 * math.sin(t / 6), 1200 + 150 * math.sin(t / 9)
            time.sleep(0.02)

# SPDX-License-Identifier: GPL-3.0-or-later
"""Does the compass turn as much as the gyro? Steel, magnets and currents nearby make it turn too much or too little.

The heading filter can miss this, because the error returns to the same value after a full turn."""
from collections import deque


class CompassCheck:
    """Fed with the angle from gyro yaw to compass heading. It is constant in a clean field, whatever it is."""

    WINDOW_S = 120.0   # longer, and gyro drift would count as a compass error
    STEP_S = 0.5
    SETTLE_S = 5.0     # after a start or a steep attitude
    MAX_TILT = 45.0    # degrees; steeper, yaw and compass heading are not well defined
    MIN_TURN = 60.0    # degrees turned before the compass can be found bad ...
    GOOD_TURN = 180.0  # ... and good again
    MAX_SWING = 12.0   # degrees between the largest and the smallest angle: at best 6 wrong to each side
    GOOD_SWING = 8.0

    def __init__(self):
        self.disturbed = False
        self.restart()

    def restart(self):
        """Gyro yaw starts again. An earlier verdict stays until a good turn."""
        self.points = deque()  # (t, turned, angle)
        self.turned = 0.0
        self.angle = self.yaw = self.start = None

    @staticmethod
    def _wrap(a):
        return (a + 180) % 360 - 180

    def add(self, t, roll, pitch, yaw, offset):
        """offset: compass heading minus gyro yaw, smoothed. Seconds and degrees."""
        if offset is None or abs(roll) > self.MAX_TILT or abs(pitch) > self.MAX_TILT:
            self.restart()
            return
        if self.start is None:
            self.start, self.yaw, self.angle = t, yaw, offset
        self.turned += self._wrap(yaw - self.yaw)
        self.angle += self._wrap(offset - self.angle)
        self.yaw = yaw
        if t - self.start < self.SETTLE_S or (self.points and t - self.points[-1][0] < self.STEP_S):
            return
        self.points.append((t, self.turned, self.angle))
        while t - self.points[0][0] > self.WINDOW_S:
            self.points.popleft()
        _, turned, angles = zip(*self.points, strict=True)
        turn, swing = max(turned) - min(turned), max(angles) - min(angles)
        if turn >= self.MIN_TURN and swing > self.MAX_SWING:
            self.disturbed = True
        elif turn >= self.GOOD_TURN and swing < self.GOOD_SWING:
            self.disturbed = False

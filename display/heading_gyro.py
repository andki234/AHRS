# SPDX-License-Identifier: GPL-3.0-or-later
"""Directional gyro, drawn like the vacuum instrument in light aircraft."""
import math

from PySide6.QtCore import QPointF, QRectF, Qt
from PySide6.QtGui import QColor, QFont, QPainterPath, QPen, QPolygonF, QRadialGradient

R_CASE, R_CARD = 188, 138  # logical pixels
KNOB = (-128, 128, 27)     # x, y, radius from the centre of the instrument
ORANGE, WHITE = QColor("#ff4a1c"), QColor("#f4f4f0")
CENTER = Qt.AlignmentFlag.AlignCenter


def bezel(g):
    """Round instrument case with a black face."""
    g.setPen(Qt.PenStyle.NoPen)
    ring = QRadialGradient(0, 0, R_CASE)
    for at, c in ((0, "#0c0c0c"), (0.77, "#0c0c0c"), (0.79, "#262626"), (0.83, "#0a0a0a"), (0.91, "#5e5e5e"),
                  (0.97, "#111111"), (1, "#2b2b2b")):
        ring.setColorAt(at, QColor(c))
    g.setBrush(ring)
    g.drawEllipse(QPointF(0, 0), R_CASE, R_CASE)
    g.setBrush(QColor("#0b0b0b"))
    g.drawEllipse(QPointF(0, 0), R_CARD + 4, R_CARD + 4)


class HeadingGyro:
    """SLAVED: follows the compass-corrected heading.
    FREE: like a real vacuum gyro. Runs on the gyro alone, drifts, and is set by hand."""

    def __init__(self):
        self.free = False
        self.card_offset = None  # card heading minus gyro yaw, in FREE
        self.epoch = None

    def heading(self, yaw, epoch, slaved):
        """What the card shows, or None when it must not be trusted."""
        if yaw is None:
            return None
        if not self.free:
            return slaved
        if epoch != self.epoch:  # the board realigned, so yaw started again from zero
            self.card_offset = None
        return None if self.card_offset is None else (yaw + self.card_offset) % 360

    def align(self, yaw, epoch, slaved):
        """PUSH: set the card to the compass."""
        if yaw is not None and slaved is not None:
            self.card_offset, self.epoch = slaved - yaw, epoch

    def turn(self, degrees):
        if self.free and self.card_offset is not None:
            self.card_offset += degrees

    def toggle(self, yaw, epoch, slaved):
        self.free = not self.free
        if self.free:
            self.card_offset = None
            self.align(yaw, epoch, slaved)

    @staticmethod
    def on_knob(x, y):
        return math.hypot(x - KNOB[0], y - KNOB[1]) <= KNOB[2] + 4

    def draw(self, g, hdg):
        """Draw around the painter's origin."""
        g.save()
        bezel(g)
        if hdg is not None:
            self.card(g, hdg)
        self.fixed_marks(g)
        if hdg is None:
            self.flag(g)
        self.knob(g)
        g.restore()

    @staticmethod
    def card(g, hdg):
        f = QFont("Arial")
        g.save()
        g.rotate(-hdg)
        for d in range(0, 360, 5):
            g.save()
            g.rotate(d)
            g.setPen(QPen(WHITE, 3.4, Qt.PenStyle.SolidLine, Qt.PenCapStyle.FlatCap))
            g.drawLine(QPointF(0, -R_CARD), QPointF(0, -R_CARD + (27 if d % 10 == 0 else 20)))
            if d % 30 == 0:
                letter = {0: "N", 90: "E", 180: "S", 270: "W"}.get(d)
                f.setPixelSize(34 if letter else 27)
                g.setFont(f)
                g.drawText(QRectF(-30, -R_CARD + 28, 60, 36), CENTER, letter or str(d // 10))
            g.restore()
        g.restore()

    @staticmethod
    def fixed_marks(g):
        g.setPen(Qt.PenStyle.NoPen)
        g.setBrush(ORANGE)
        for a in range(45, 360, 45):
            g.save()
            g.rotate(a)
            g.drawPolygon(QPolygonF([QPointF(0, -R_CARD + 14), QPointF(-6, -R_CARD - 3), QPointF(6, -R_CARD - 3)]))
            g.restore()
        # Right half of the aircraft; the left half is its mirror image
        half = ((0, -98), (7, -84), (12, -62), (14, -38), (72, 4), (75, 12), (75, 28), (13, 10), (10, 54),
                (31, 72), (33, 86), (3, 76), (0, 85))
        path = QPainterPath(QPointF(*half[0]))
        for x, y in half[1:]:
            path.lineTo(x, y)
        for x, y in reversed(half[:-1]):
            path.lineTo(-x, y)
        path.closeSubpath()
        g.setBrush(Qt.BrushStyle.NoBrush)
        g.setPen(QPen(ORANGE, 2.6, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap, Qt.PenJoinStyle.RoundJoin))
        g.drawPath(path)
        g.drawLine(QPointF(0, -98), QPointF(0, -R_CARD + 2))  # lubber line

    @staticmethod
    def flag(g):
        g.setPen(Qt.PenStyle.NoPen)
        g.setBrush(QColor("#d01010"))
        g.drawRect(QRectF(-48, -19, 96, 38))
        f = QFont("Arial")
        f.setPixelSize(27)
        f.setBold(True)
        g.setFont(f)
        g.setPen(WHITE)
        g.drawText(QRectF(-48, -19, 96, 38), CENTER, "HDG")

    @staticmethod
    def knob(g):
        x, y, r = KNOB
        g.setPen(QPen(QColor("#050505"), 2))
        for k, c in ((1, "#8a8a8a"), (0.9, "#1b1b1b"), (0.82, "#6a6a6a"), (0.74, "#0d0d0d")):
            g.setBrush(QColor(c))
            g.drawEllipse(QPointF(x, y), r * k, r * k)
        f = QFont("Arial")
        f.setPixelSize(11)
        g.setFont(f)
        g.setPen(QColor("#c8c8c8"))
        g.drawText(QRectF(x - r, y - r, 2 * r, 2 * r), CENTER, "PUSH")

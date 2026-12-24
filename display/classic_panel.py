# SPDX-License-Identifier: GPL-3.0-or-later
"""Attitude indicator and turn-and-slip indicator, drawn like the gyro instruments in older light aircraft.

Bank marks at 10, 20, 30, 60 and 90 degrees, as the Cessna 172N handbook describes. The bank scale turns with
the horizon and the index at the top is fixed. The needle on a side mark is a turn of 3 deg/s: 2 minutes for a
full circle."""
import math

from heading_glass import AMBER, font
from heading_gyro import CENTER, ORANGE, R_CARD, WHITE, bezel
from PySide6.QtCore import QPointF, QRectF, Qt
from PySide6.QtGui import QColor, QFont, QPainterPath, QPen, QPolygonF, QRadialGradient

CELL = 400            # four places, each this wide and high
DG_X, DG_Y = 1.5 * CELL, 1.5 * CELL  # heading gyro
R_DRUM = 106          # inner part, moves in pitch too; outside it the bank ring only turns
PX_PER_DEG = 3.9
SKY, GROUND = QColor("#2f86c9"), QColor("#6b4423")
SKY_RING, GROUND_RING = QColor("#2470ad"), QColor("#553419")
STANDARD_RATE = 3.0   # deg/s
MARK_ANGLE = 22.0     # needle angle at standard rate
MAX_ANGLE = 42.0      # the needle stops here
BALL_R = 15.0
BALL_PX = 2 * BALL_R / 0.114  # per g; one ball width is about 6.5 degrees
BALL_MAX = 64.0
TUBE_R = 260.0        # radius of the bent glass tube


def needle_angle(turn):
    """Degrees from upright, right positive, for a turn rate in deg/s."""
    return max(-MAX_ANGLE, min(MAX_ANGLE, turn / STANDARD_RATE * MARK_ANGLE))


def ball_offset(slip):
    """Pixels from the middle, right positive."""
    return max(-BALL_MAX, min(BALL_MAX, slip * BALL_PX))


def _font(g, px, bold=False):
    f = QFont("Arial")
    f.setPixelSize(px)
    f.setBold(bold)
    g.setFont(f)


def _polygon(g, *points):
    g.drawPolygon(QPolygonF([QPointF(*p) for p in points]))


def _round_clip(g, r):
    path = QPainterPath()
    path.addEllipse(QPointF(0, 0), r, r)
    g.setClipPath(path, Qt.ClipOperation.IntersectClip)


def attitude(g, att, title="", detail=""):
    """Draw around the painter's origin. Without an attitude the horizon is covered: title and detail say why."""
    g.save()
    bezel(g)
    if att is None:
        _covered(g, title, detail)
    else:
        _horizon(g, att.roll, att.pitch)
        _miniature(g)
    g.setPen(QPen(QColor("#202020"), 1))  # index at the top of the case
    g.setBrush(ORANGE)
    _polygon(g, (0, -R_CARD + 24), (-10, -R_CARD - 1), (10, -R_CARD - 1))
    g.restore()


def _horizon(g, roll, pitch):
    g.save()
    _round_clip(g, R_CARD)
    g.rotate(-roll)
    far = 2 * R_CARD
    g.fillRect(QRectF(-far, -far, 2 * far, far), SKY_RING)
    g.fillRect(QRectF(-far, 0, 2 * far, far), GROUND_RING)
    for a in (-90, -60, -30, -20, -10, 0, 10, 20, 30, 60, 90):
        big = a % 30 == 0
        g.save()
        g.rotate(a)
        g.setPen(QPen(WHITE, 4.5 if big else 2.5, Qt.PenStyle.SolidLine, Qt.PenCapStyle.FlatCap))
        g.drawLine(QPointF(0, -R_CARD), QPointF(0, -R_DRUM - (2 if big else 12)))
        g.restore()
    g.save()
    _round_clip(g, R_DRUM)
    y0 = pitch * PX_PER_DEG
    far = 1000
    g.fillRect(QRectF(-far, y0 - far, 2 * far, far), SKY)
    g.fillRect(QRectF(-far, y0, 2 * far, far), GROUND)
    g.setPen(QPen(QColor(255, 255, 255, 60), 1.5))
    for x in range(-600, 601, 100):  # lines that meet at the horizon give the ground depth
        g.drawLine(QPointF(0, y0), QPointF(x, y0 + 150))
    g.setPen(QPen(WHITE, 3))
    g.drawLine(QPointF(-R_DRUM, y0), QPointF(R_DRUM, y0))
    _font(g, 13)
    for d in range(-90, 91, 5):
        y = y0 - d * PX_PER_DEG
        if d == 0 or abs(y) > R_DRUM:
            continue
        half = 30 if d % 10 == 0 else 15
        g.setPen(QPen(WHITE, 2))
        g.drawLine(QPointF(-half, y), QPointF(half, y))
        if d % 10 == 0:
            for x in (-half - 24, half + 2):
                g.drawText(QRectF(x, y - 9, 22, 18), CENTER, str(abs(d)))
    g.restore()
    g.restore()
    g.setBrush(Qt.BrushStyle.NoBrush)  # Qt does not smooth clipped edges, so rings cover them
    for color, width, r in (("#14293a", 2.5, R_DRUM), ("#0b0b0b", 5, R_CARD + 1.5)):
        g.setPen(QPen(QColor(color), width))
        g.drawEllipse(QPointF(0, 0), r, r)


def _miniature(g):
    g.setBrush(QColor("#0c0c0c"))  # its stand
    g.setPen(Qt.PenStyle.NoPen)
    path = QPainterPath(QPointF(-46, 130))
    path.quadTo(QPointF(-10, 100), QPointF(-4, 62))
    path.lineTo(4, 62)
    path.quadTo(QPointF(10, 100), QPointF(46, 130))
    path.quadTo(QPointF(0, 147), QPointF(-46, 130))  # along the edge of the case
    path.closeSubpath()
    g.drawPath(path)
    for color, width in ((QColor("#101010"), 8), (ORANGE, 5)):
        g.setPen(QPen(color, width, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap, Qt.PenJoinStyle.RoundJoin))
        g.setBrush(Qt.BrushStyle.NoBrush)
        for s in (-1, 1):
            g.drawPolyline(QPolygonF([QPointF(s * 78, 0), QPointF(s * 28, 0), QPointF(s * 14, 13), QPointF(0, 13)]))
    g.setPen(QPen(QColor("#101010"), 1.5))
    g.setBrush(ORANGE)
    g.drawEllipse(QPointF(0, 0), 4.5, 4.5)


def _covered(g, title, detail):
    g.setPen(Qt.PenStyle.NoPen)
    g.setBrush(QColor("#101010"))
    g.drawEllipse(QPointF(0, 0), R_CARD, R_CARD)
    align = title == "ALIGN"
    color = QColor("#ffb400") if align else QColor("#ff2020")
    if not align:
        g.setPen(QPen(color, 6))
        for s in (-1, 1):
            g.drawLine(QPointF(-92 * s, -92), QPointF(92 * s, 92))
        g.fillRect(QRectF(-100, -30, 200, 60), QColor("#101010"))
    g.setPen(color)
    _font(g, 28, True)
    g.drawText(QRectF(-130, -30, 260, 36), CENTER, title)
    _font(g, 14)
    g.drawText(QRectF(-130, 6, 260, 22), CENTER, detail)


def turn_and_slip(g, att):
    """Needle and ball. Without an attitude the needle is gone and a flag is shown."""
    g.save()
    bezel(g)
    g.setPen(Qt.PenStyle.NoPen)
    g.setBrush(WHITE)
    for a in (-MARK_ANGLE, 0.0, MARK_ANGLE):
        g.save()
        g.translate(0, 34)
        g.rotate(a)
        _polygon(g, (-10, -156), (0, -166), (10, -156), (10, -138), (-10, -138))
        g.restore()
    g.setPen(WHITE)
    _font(g, 30, True)
    g.drawText(QRectF(-122, -40, 40, 40), CENTER, "L")
    g.drawText(QRectF(82, -40, 40, 40), CENTER, "R")
    _font(g, 14, True)
    g.drawText(QRectF(-80, 107, 160, 18), CENTER, "2 MIN TURN")
    if att is None:
        g.fillRect(QRectF(-48, -52, 96, 38), QColor("#d01010"))
        _font(g, 27, True)
        g.drawText(QRectF(-48, -52, 96, 38), CENTER, "OFF")
    else:
        g.save()
        g.translate(0, 34)
        g.rotate(needle_angle(att.turn))
        g.setPen(Qt.PenStyle.NoPen)
        g.setBrush(WHITE)
        _polygon(g, (-3, 0), (-4, -78), (-10, -92), (-10, -122), (0, -132), (10, -122), (10, -92), (4, -78), (3, 0))
        g.restore()
        g.setPen(Qt.PenStyle.NoPen)
        for r, c in ((13, "#4a4a4a"), (12, "#1c1c1c"), (4, "#383838")):
            g.setBrush(QColor(c))
            g.drawEllipse(QPointF(0, 34), r, r)
    _tube(g, None if att is None else ball_offset(att.slip))
    g.restore()


def _tube(g, x):
    """The glass tube bends upwards at the ends, so the ball rests in the middle."""
    span = math.degrees((BALL_MAX + BALL_R) / TUBE_R)
    middle = 80 - TUBE_R  # centre of the bend
    box = QRectF(-TUBE_R, middle - TUBE_R, 2 * TUBE_R, 2 * TUBE_R)
    g.setBrush(Qt.BrushStyle.NoBrush)
    for color, width in (("#77776f", 40), ("#aeab93", 36), ("#c6c3aa", 31), ("#d6d3ba", 25), ("#dfdcc6", 17)):
        g.setPen(QPen(QColor(color), width, Qt.PenStyle.SolidLine, Qt.PenCapStyle.FlatCap))
        g.drawArc(box, round((270 - span) * 16), round(2 * span * 16))
    if x is not None:
        g.setPen(Qt.PenStyle.NoPen)
        y = middle + math.sqrt(TUBE_R ** 2 - x ** 2)
        shine = QRadialGradient(x - 5, y - 6, BALL_R * 1.3)
        for at, c in ((0, "#8a8a8a"), (0.25, "#3a3a3a"), (0.7, "#0c0c0c"), (1, "#050505")):
            shine.setColorAt(at, QColor(c))
        g.setBrush(shine)
        g.drawEllipse(QPointF(x, y), BALL_R, BALL_R)
    g.setPen(QPen(QColor("#101010"), 2.5))
    for lx in (-BALL_R - 2, BALL_R + 2):
        g.drawLine(QPointF(lx, 61), QPointF(lx, 98))


def draw(g, v):
    """Horizon above heading gyro, and needle and ball to the left, as in the usual six-instrument panel."""
    g.fillRect(QRectF(0, 0, 2 * CELL, 2 * CELL), QColor("#1d1f21"))
    title = "ATT FAIL" if v.status == "FAIL" else v.status
    for x, y, instrument in ((1.5, 0.5, lambda: attitude(g, v.att, title, v.detail)),
                       (0.5, 1.5, lambda: turn_and_slip(g, v.att)),
                       (1.5, 1.5, lambda: v.gyro.draw(g, v.shown))):
        g.save()
        g.translate(x * CELL, y * CELL)
        instrument()
        g.restore()
    _texts(g, v)


def _texts(g, v):
    for y, name, value in ((40, "GROUND SPEED  KT", v.speed), (150, "GPS ALTITUDE  FT", v.alt)):
        g.setPen(QColor("#b8b8b8"))
        g.setFont(font(15))
        g.drawText(QRectF(60, y, 280, 22), CENTER, name)
        g.setPen(QPen(QColor("#5e5e5e"), 2))
        g.setBrush(QColor("#0b0b0b"))
        g.drawRoundedRect(QRectF(100, y + 26, 200, 54), 6, 6)
        g.setPen(AMBER if value is None else WHITE)
        g.setFont(font(24 if value is None else 34, True))
        g.drawText(QRectF(100, y + 26, 200, 54), CENTER, "NO GPS" if value is None else f"{value:.0f}")
    notes = ["SIMULATION" if v.demo else
             "GPS SIMULATION: NOT REAL HEADING" if v.gps else
             "NO GPS: ATT DEGRADED IN TURNS" if v.att and v.speed is None else "",
             v.heading_note, v.sync_text, v.level_text, "FREE GYRO" if v.free else ""]
    g.setPen(AMBER)
    g.setFont(font(15, True))
    for i, text in enumerate(n for n in notes if n):
        g.drawText(QRectF(10, 268 + 22 * i, 380, 22), CENTER, text)

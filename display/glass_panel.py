# SPDX-License-Identifier: GPL-3.0-or-later
"""The style "glass": horizon with tapes, and the heading rose below it."""
import math

import heading_glass
from gps_nav import airspeed_text, wind_text
from heading_glass import AMBER, CENTER, RED, WHITE, font
from PySide6.QtCore import QPointF, QRectF, Qt
from PySide6.QtGui import QColor, QLinearGradient, QPainterPath, QPen, QPolygonF

W, H = 640, 480
H_ALL = 874  # with the heading rose below the horizon
CX, CY = 319, 269  # aircraft symbol
PX_PER_DEG = 6.15
ARC_Y, ARC_R = 301, 205
STANDARD_RATE = 3.0  # deg/s
YELLOW = QColor("#ffff3c")
PANEL = QColor(20, 20, 20, 165)


def draw(g, v):
    """v: the same as for pfd_full.draw."""
    att = v.att
    _heading_rose(g, v)
    g.setClipRect(QRectF(0, 0, W, H))
    if att:
        _horizon(g, att.roll, att.pitch)
        _roll_arc(g, att.roll)
        _aircraft(g)
        _slip(g, att.slip, att.turn)
    else:
        g.fillRect(QRectF(0, 0, W, H), QColor("#101010"))
        _no_attitude(g, v.status, v.detail)
    gps = v.speed is not None
    _tape(g, QRectF(0, 131, 62, 278), v.speed, 10, "KTS", "GS", right=False)
    _tape(g, QRectF(577, 131, 63, 278), v.alt, 100, "FEET", "GPS ALT", right=True)
    _heading_tape(g, v)
    g.setFont(font(11, True))
    g.setPen(AMBER)
    if v.sim:
        g.drawText(QRectF(70, 48, 240, 16), Qt.AlignmentFlag.AlignLeft, "GPS SIMULATION: NOT REAL HEADING")
    elif att and not gps:
        g.drawText(QRectF(70, 48, 240, 16), Qt.AlignmentFlag.AlignLeft, "NO GPS: ATT DEGRADED IN TURNS")
    if v.demo:
        g.drawText(QRectF(70, 48, 240, 16), Qt.AlignmentFlag.AlignLeft, "SIMULATION")
    g.drawText(QRectF(70, 62, 240, 16), Qt.AlignmentFlag.AlignLeft, v.level_text)


def _heading_rose(g, v):
    back = QLinearGradient(0, H, 0, H_ALL)
    back.setColorAt(0, QColor("#26354a"))
    back.setColorAt(1, QColor("#0d131c"))
    g.fillRect(QRectF(0, H, W, H_ALL - H), back)
    g.save()
    g.translate(W / 2, H + 222)
    heading_glass.draw(g, v.shown, v.att.turn if v.att else 0.0, v.bug, v.free,
                       source="GPS SIM" if v.sim else "MAG")
    g.restore()
    if v.gps and v.att and not v.sim:
        for x, title, text in ((20, "WIND EST", wind_text(v.gps)), (510, "TAS EST", airspeed_text(v.gps))):
            heading_glass.side_box(g, x, H_ALL - 60, title, text, WHITE)


def _horizon(g, roll, pitch):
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


def _roll_arc(g, roll):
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


def _aircraft(g):
    g.setPen(QPen(QColor(60, 60, 0), 1))
    g.setBrush(YELLOW)
    g.drawRect(QRectF(313, 264, 12, 12))
    g.drawPolygon(QPolygonF([QPointF(*p) for p in
                             ((199, 264), (290, 264), (290, 288), (280, 288), (280, 274), (199, 274))]))
    g.drawPolygon(QPolygonF([QPointF(*p) for p in
                             ((438, 264), (347, 264), (347, 288), (357, 288), (357, 274), (438, 274))]))


def _slip(g, slip, turn):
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


def _tape(g, r, value, step, unit, name, right):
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


def _heading_tape(g, v):
    hdg = v.hdg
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
               v.heading_note)
    g.drawText(QRectF(370, 62, 200, 16), Qt.AlignmentFlag.AlignRight, v.sync_text)


def _no_attitude(g, status, detail):
    if status == "ALIGN":
        g.setPen(AMBER)
        g.setFont(font(34, True))
        g.drawText(QRectF(70, 200, 500, 60), CENTER, "ALIGN")
        g.setFont(font(18))
        g.drawText(QRectF(70, 255, 500, 40), CENTER, detail)
        return
    g.setPen(QPen(RED, 6))
    g.drawLine(QPointF(75, 60), QPointF(565, 465))
    g.drawLine(QPointF(565, 60), QPointF(75, 465))
    g.fillRect(QRectF(200, 222, 240, 84), QColor("#101010"))
    g.setFont(font(34, True))
    g.drawText(QRectF(200, 222, 240, 50), CENTER, "ATT FAIL" if status == "FAIL" else status)
    g.setFont(font(15))
    g.drawText(QRectF(200, 268, 240, 34), CENTER, detail)

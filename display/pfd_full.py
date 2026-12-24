# SPDX-License-Identifier: GPL-3.0-or-later
"""Full-screen glass cockpit: attitude over the whole screen with everything else on top of it.

The arrangement takes ideas from the Garmin G1000 (NXi pilot's guide 190-02177-00, section 2).
Values without a source are shown as missing."""
import math

import heading_glass
import soft_keys
from gps_nav import airspeed_text, wind_text
from gps_sim import ESSP, distance_bearing
from heading_glass import AMBER, CENTER, CYAN, MAGENTA, RED, WHITE, font, three_digits
from PySide6.QtCore import QPointF, QRectF, Qt
from PySide6.QtGui import QColor, QLinearGradient, QPen, QPolygonF
from state import INS

W, H = 1024, 768
CX, CY = 460, 268      # aircraft symbol
PX_PER_DEG = 7.4
LADDER = 112           # the pitch ladder ends here, above the heading box
ARC_R = 178
ROSE_Y, ROSE_SCALE = 578, 0.86
TOP, KEYS_Y = 44, 734
SLIP_PX = 232          # per g; one mark width is about 6.5 degrees, like one ball width
YELLOW, GREEN, GREY = QColor("#ffff3c"), QColor("#40f060"), QColor("#9aa3b0")
BOX = QColor(0, 0, 0, 235)
TAPE = QColor(10, 14, 20, 120)
TREND_S = 6
MAP = QRectF(14, 462, 264, 264)
RANGES = (2, 5, 10, 20, 50, 100, 200)  # nautical miles from the aircraft to the ring
LEFT = Qt.AlignmentFlag.AlignVCenter | Qt.AlignmentFlag.AlignLeft
RIGHT = Qt.AlignmentFlag.AlignVCenter | Qt.AlignmentFlag.AlignRight
KEYS = ("BUG SYNC", "FREE", "SET CMPS", "GPS SIM", "LEVEL", "", "DIM", "BRIGHT", "", "SETTINGS")


def unusual(roll, pitch):
    """Extreme attitude: show only what is needed to recover."""
    return pitch > 30 or pitch < -20 or abs(roll) > 65


def pitch_mark(d):
    """Half length of the ladder mark at d degrees; 0 = no mark."""
    if d % 10 == 0:
        return 52
    if d % 5 == 0:
        return 28 if -25 <= d <= 45 else 0
    return 13 if abs(d) < 20 else 0


def poly(g, *points):
    g.drawPolygon(QPolygonF([QPointF(*p) for p in points]))


def draw(g, v):
    """v: status, detail, att, hdg (compass), shown (heading gyro), speed, alt, bug, free, notes, clock,
    calibrated, proved, unusual, gps (GpsNav, GpsSim or None), sim (it is GpsSim),
    satellites (or None), demo. The other styles also use level_text, sync_text,
    heading_note and gyro (HeadingGyro)."""
    if v.att:
        _horizon(g, v.att.roll, v.att.pitch)
        _roll(g, v.att.roll, v.att.slip)
        _aircraft(g)
    else:
        g.fillRect(QRectF(0, 0, W, H), QColor("#0c0e11"))
        _no_attitude(g, v.status, v.detail)
    _tape(g, QRectF(118, 108, 84, 300), v.speed, 10, 2, "GS", "KT", right=False)
    _tape(g, QRectF(718, 108, 96, 300), v.alt, 100, 5, "GPS ALT", "FT", right=True)
    if v.gps and v.att:
        _tape_trend(g, 202, v.gps.accel_kt_s * TREND_S * 5)
        _tape_trend(g, 718, v.gps.vs_fpm / 60 * TREND_S * 0.5)
        _vertical_speed(g, v.gps.vs_fpm)
        if not v.unusual:
            _map(g, v.gps, v.sim)
            _position(g, v)
    g.save()
    g.translate(CX, ROSE_Y)
    g.scale(ROSE_SCALE, ROSE_SCALE)
    heading_glass.draw(g, v.shown, v.att.turn if v.att else 0.0, v.bug, v.free, alpha=165, boxes=not v.unusual,
                       source="GPS SIM" if v.sim else "MAG",
                       track=v.gps.track if v.sim and v.att else None)  # the real one is true, the rose magnetic
    g.restore()
    _top(g, v)
    if not v.unusual:
        soft_keys.draw_keys(g, {"FREE": v.free, "GPS SIM": v.sim}, KEYS, W, KEYS_Y)


def _horizon(g, roll, pitch):
    g.save()
    g.translate(CX, CY)
    g.rotate(-roll)
    y0, far = pitch * PX_PER_DEG, 2500
    sky = QLinearGradient(0, y0 - 330, 0, y0)
    sky.setColorAt(0, QColor("#0a47c4"))
    sky.setColorAt(1, QColor("#4f9ff0"))
    ground = QLinearGradient(0, y0, 0, y0 + 330)
    ground.setColorAt(0, QColor("#7a4a1e"))
    ground.setColorAt(1, QColor("#3f2410"))
    g.fillRect(QRectF(-far, y0 - far, 2 * far, far), sky)
    g.fillRect(QRectF(-far, y0, 2 * far, far), ground)
    g.setPen(QPen(WHITE, 2))
    g.drawLine(QPointF(-far, y0), QPointF(far, y0))
    g.setFont(font(18, True))
    for half_deg in range(-180, 181, 5):  # every 2.5 degrees
        d = half_deg / 2
        y = y0 - d * PX_PER_DEG
        half = pitch_mark(d)
        if d == 0 or not half or abs(y) > LADDER:
            continue
        g.setPen(QPen(WHITE, 2.4 if d % 5 == 0 else 1.6))
        g.drawLine(QPointF(-half, y), QPointF(half, y))
        if d % 10 == 0:
            g.drawText(QRectF(-half - 38, y - 12, 32, 24), RIGHT, f"{abs(d):.0f}")
            g.drawText(QRectF(half + 6, y - 12, 32, 24), LEFT, f"{abs(d):.0f}")
    # Red chevrons point to the horizon in unusual attitudes
    g.setPen(QPen(RED, 9, Qt.PenStyle.SolidLine, Qt.PenCapStyle.FlatCap, Qt.PenJoinStyle.MiterJoin))
    for d in (-75, -60, -45, -30, 50, 65, 80):
        y, s = y0 - d * PX_PER_DEG, 1 if d > 0 else -1
        if abs(y) < LADDER:
            g.drawPolyline(QPolygonF([QPointF(-34, y - 17 * s), QPointF(0, y + 17 * s), QPointF(34, y - 17 * s)]))
    g.restore()


def _roll(g, roll, slip):
    g.save()
    g.translate(CX, CY)
    g.rotate(-roll)
    g.setPen(QPen(WHITE, 2.4))
    g.setBrush(Qt.BrushStyle.NoBrush)
    g.drawArc(QRectF(-ARC_R, -ARC_R, 2 * ARC_R, 2 * ARC_R), 30 * 16, 120 * 16)
    for a in (-60, -45, -30, -20, -10, 10, 20, 30, 45, 60):
        g.save()
        g.rotate(a)
        g.drawLine(QPointF(0, -ARC_R), QPointF(0, -ARC_R - (18 if a % 30 == 0 else 10)))
        g.restore()
    g.setPen(Qt.PenStyle.NoPen)
    g.setBrush(WHITE)
    poly(g, (0, -ARC_R), (-10, -ARC_R - 17), (10, -ARC_R - 17))
    g.restore()
    top = CY - ARC_R + 3
    g.setPen(QPen(QColor(0, 0, 0, 150), 1))
    g.setBrush(WHITE)
    poly(g, (CX, top), (CX - 12, top + 19), (CX + 12, top + 19))
    x = CX + max(-60.0, min(60.0, slip * SLIP_PX))  # same direction as the ball
    poly(g, (x - 13, top + 22), (x + 13, top + 22), (x + 17, top + 29), (x - 17, top + 29))


def _aircraft(g):
    g.setPen(QPen(QColor(0, 0, 0, 200), 1.2))
    g.setBrush(YELLOW)
    for s in (-1, 1):
        poly(g, (CX, CY), (CX + s * 118, CY + 22), (CX + s * 118, CY + 32), (CX + s * 62, CY + 32))
        poly(g, (CX + s * 146, CY - 4), (CX + s * 188, CY - 4), (CX + s * 188, CY + 4), (CX + s * 146, CY + 4))


def _tape(g, r, value, step, minor, name, unit, right):
    g.setPen(QPen(QColor(255, 255, 255, 170), 1.4))
    g.setBrush(TAPE)
    g.drawRect(r)
    g.setBrush(BOX)
    label = QRectF(r.left(), r.bottom(), r.width(), 24)
    g.drawRect(label)
    g.setPen(WHITE)
    g.setFont(font(14, True))
    g.drawText(label, CENTER, f"{name} {unit}")
    if value is None:
        g.setPen(QPen(RED, 3))
        g.drawLine(r.topLeft(), r.bottomRight())
        g.drawLine(r.topRight(), r.bottomLeft())
        box = QRectF(r.left() + 6, CY - 17, r.width() - 12, 34)
        g.fillRect(box, BOX)
        g.setPen(AMBER)
        g.setFont(font(17, True))
        g.drawText(box, CENTER, "NO GPS")
        return
    g.save()
    g.setClipRect(r)
    px = 50 / step  # six steps on the tape
    edge, inward = (r.left(), 1) if right else (r.right(), -1)
    g.setFont(font(18))
    g.setPen(QPen(WHITE, 1.8))
    small = step / minor
    for n in range(int((value - 170 / px) // small), int((value + 170 / px) // small) + 1):
        if n < 0 and not right:
            continue
        y, major = CY - (n * small - value) * px, n % minor == 0
        g.drawLine(QPointF(edge, y), QPointF(edge + inward * (14 if major else 8), y))
        if major:
            text = QRectF(r.left() + 20, y - 12, r.width() - 24, 24) if right else \
                QRectF(r.left() + 4, y - 12, r.width() - 24, 24)
            g.drawText(text, LEFT if right else RIGHT, f"{n * small:.0f}")
    g.restore()
    g.setPen(QPen(WHITE, 1.2))
    g.setBrush(QColor("#000000"))
    a, b, tip = (r.left() + 12, r.right() + 4, r.left()) if right else (r.right() - 12, r.left() - 4, r.right())
    poly(g, (b, CY - 19), (a, CY - 19), (a, CY - 7), (tip, CY), (a, CY + 7), (a, CY + 19), (b, CY + 19))
    g.setFont(font(24, True))
    g.drawText(QRectF(min(a, b), CY - 19, abs(a - b), 38), CENTER, f"{value:.0f}")


def _tape_trend(g, x, pixels):
    """Where the value will be in six seconds."""
    pixels = max(-CY + 108.0, min(408.0 - CY, -pixels))
    if abs(pixels) >= 2:
        g.fillRect(QRectF(x - 2, min(CY, CY + pixels), 5, abs(pixels)), MAGENTA)


def _vertical_speed(g, fpm):
    x, px = 814, 60  # pixels per 1000 ft/min
    g.setPen(QPen(QColor(255, 255, 255, 170), 1.4))
    g.setBrush(TAPE)
    g.drawRect(QRectF(x, CY - 135, 42, 270))
    g.setFont(font(15))
    g.setPen(QPen(WHITE, 1.8))
    for k in range(-4, 5):
        y = CY - k * px / 2
        g.drawLine(QPointF(x, y), QPointF(x + (14 if k % 2 == 0 else 8), y))
        if k % 2 == 0 and k:
            g.drawText(QRectF(x + 18, y - 10, 20, 20), LEFT, str(abs(k) // 2))
    y = CY - max(-2.15, min(2.15, fpm / 1000)) * px
    g.setPen(QPen(WHITE, 1.2))
    g.setBrush(QColor("#000000"))
    poly(g, (x, y), (x + 12, y - 12), (x + 72, y - 12), (x + 72, y + 12), (x + 12, y + 12))
    g.setFont(font(16, True))
    text = round(fpm / 50) * 50
    g.drawText(QRectF(x + 12, y - 12, 57, 24), RIGHT, str(text) if abs(text) >= 100 else "0")


def _map(g, gps, sim):
    """Track up, or north up when standing, with the aircraft in the middle.

    No terrain or airspace, only the start airport and the path flown."""
    miles, bearing = distance_bearing(gps.lat, gps.lon, *ESSP[:2])
    reach = next((r for r in RANGES if miles < r * 1.1), RANGES[-1])
    radius = 104
    up = gps.track or 0.0
    g.save()
    g.setClipRect(MAP, Qt.ClipOperation.IntersectClip)
    g.fillRect(MAP, QColor("#05080c"))
    g.translate(MAP.center())
    g.setBrush(Qt.BrushStyle.NoBrush)
    g.setPen(QPen(QColor(255, 255, 255, 120), 1.2))
    g.drawEllipse(QPointF(0, 0), radius, radius)

    def place(distance, direction):
        a = math.radians(direction - up)
        return QPointF(distance * math.sin(a) * radius / reach, -distance * math.cos(a) * radius / reach)

    g.setFont(font(14, True))
    for d, name in ((0, "N"), (90, "E"), (180, "S"), (270, "W")):
        p = place(reach, d)
        g.setPen(WHITE)
        g.drawText(QRectF(p.x() * 1.13 - 10, p.y() * 1.13 - 10, 20, 20), CENTER, name)
    g.setPen(QPen(CYAN, 2))
    path = [place(*distance_bearing(gps.lat, gps.lon, *point)) for point in list(gps.trail)]
    g.drawPolyline(QPolygonF(path + [QPointF(0, 0)]))
    p = place(miles, bearing)
    g.setPen(QPen(MAGENTA, 2))
    g.drawEllipse(p, 6, 6)
    g.drawLine(QPointF(p.x() - 10, p.y()), QPointF(p.x() + 10, p.y()))
    g.drawText(QRectF(p.x() + 10, p.y() + 4, 50, 18), LEFT, "ESSP")
    g.setPen(Qt.PenStyle.NoPen)
    g.setBrush(WHITE)
    poly(g, (0, -11), (8, 9), (0, 4), (-8, 9))
    g.restore()
    g.setPen(QPen(QColor(255, 255, 255, 170), 1.4))
    g.setBrush(Qt.BrushStyle.NoBrush)
    g.drawRect(MAP)
    for box, text, color in ((QRectF(MAP.right() - 82, MAP.top(), 82, 20),
                              "NORTH UP" if gps.track is None else "TRACK UP", WHITE),
                             (QRectF(MAP.right() - 58, MAP.bottom() - 20, 58, 20), f"{reach} NM", CYAN),
                             (QRectF(MAP.left(), MAP.bottom() - 20, 76, 20), "SIMULATED" if sim else "", AMBER)):
        if not text:
            continue
        g.setPen(QPen(QColor(255, 255, 255, 170), 1))
        g.setBrush(BOX)
        g.drawRect(box)
        g.setPen(color)
        g.setFont(font(12, True))
        g.drawText(box, CENTER, text)


def angle(value, digits, signs):
    """58.5863 -> N58°35.18'"""
    minutes = round(abs(value) * 6000)  # hundredths
    return f"{signs[value < 0]}{minutes // 6000:0{digits}d}°{minutes % 6000 / 100:05.2f}'"


def _position(g, v):
    gps = v.gps
    miles, bearing = distance_bearing(gps.lat, gps.lon, *ESSP[:2])
    r = QRectF(746, 512, 264, 214)
    g.setPen(QPen(QColor(255, 255, 255, 170), 1.4))
    g.setBrush(QColor(0, 0, 0, 190))
    g.drawRect(r)
    source = ("SIMULATED", AMBER) if v.sim else (f"±{gps.sigma:.0f} M   {v.satellites or 0} SAT", GREEN)
    track = "---" if gps.track is None else three_digits(gps.track) + ("°" if v.sim else "° TRUE")
    rows = (("GPS", *source),
            ("POS", angle(gps.lat, 2, "NS"), WHITE), ("", angle(gps.lon, 3, "EW"), WHITE),
            ("TRK", track, MAGENTA),
            ("WIND", wind_text(gps) + ("" if gps.wind_kt is None else "  EST"), WHITE),
            ("TAS", airspeed_text(gps) + ("" if gps.tas_kt is None else "  EST"), WHITE),  # not measured
            ("ESSP", f"{miles:.1f} NM   " + (three_digits(bearing) + "°" if miles >= 0.05 else "---"), MAGENTA))
    for i, (name, text, color) in enumerate(rows):
        y = r.top() + 6 + i * 29
        g.setPen(GREY)
        g.setFont(font(13))
        g.drawText(QRectF(r.left() + 12, y, 50, 28), LEFT, name)
        g.setPen(color)
        g.setFont(font(17, True))
        g.drawText(QRectF(r.left() + 66, y, 190, 28), LEFT, text)


def _top(g, v):
    g.fillRect(QRectF(0, 0, W, TOP), QColor("#000000"))
    g.fillRect(QRectF(0, TOP - 1, W, 1.5), QColor(255, 255, 255, 190))
    att = {"OK": ("SIMULATED", AMBER) if v.demo else ("ATT OK", GREEN) if v.att and v.att.mode == INS else
           ("ATT DEGRADED", AMBER)}.get(
        v.status, (v.status, AMBER if v.status == "ALIGN" else RED))
    hdg = ("NO COMPASS", AMBER) if v.hdg is None else ("MAG NOT CAL", AMBER) if not v.calibrated else \
        ("MAG OK", GREEN) if v.proved else ("NOT PROVED", AMBER)
    if v.free:  # the rose shows the gyro, not the compass
        hdg = ("FREE GYRO", AMBER)
    if v.sim or v.demo:
        hdg = ("SIMULATED", AMBER)
    gps = ("SIMULATED", AMBER) if v.sim or v.demo else \
        ("OK", GREEN) if v.att and v.att.mode == INS else ("NOT USED", AMBER) if v.speed is not None else \
        ("NO GPS", AMBER) if v.satellites is None else (f"SEARCHING {v.satellites}", AMBER)
    for i, (name, (text, color)) in enumerate((("ATT", att), ("HDG", hdg), ("GPS", gps))):
        x = i * 190
        g.setPen(GREY)
        g.setFont(font(12))
        g.drawText(QRectF(x + 12, 0, 40, TOP), LEFT, name)
        g.setPen(color)
        g.setFont(font(16, True))
        g.drawText(QRectF(x + 46, 0, 140, TOP), LEFT, text)
        g.fillRect(QRectF(x + 189, 6, 1, TOP - 12), QColor(255, 255, 255, 110))
    g.setPen(AMBER)
    g.setFont(font(14, True))
    g.drawText(QRectF(582, 0, 320, TOP), LEFT, "   ".join(v.notes))
    if not v.unusual:
        g.setPen(WHITE)
        g.setFont(font(16, True))
        g.drawText(QRectF(904, 0, 110, TOP), RIGHT, v.clock)


def _no_attitude(g, status, detail):
    if status != "ALIGN":
        g.setPen(QPen(RED, 6))
        g.drawLine(QPointF(CX - 230, 80), QPointF(CX + 230, 405))
        g.drawLine(QPointF(CX + 230, 80), QPointF(CX - 230, 405))
    box = QRectF(CX - 150, CY - 46, 300, 92)
    g.fillRect(box, QColor("#0c0e11"))
    g.setPen(AMBER if status == "ALIGN" else RED)
    g.setFont(font(36, True))
    g.drawText(box.adjusted(0, 0, 0, -36), CENTER, "ATT FAIL" if status == "FAIL" else status)
    g.setFont(font(16))
    g.drawText(box.adjusted(0, 52, 0, 0), CENTER, detail)

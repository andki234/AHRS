# SPDX-License-Identifier: GPL-3.0-or-later
"""Glass cockpit heading display: rotating rose, digital heading, heading bug and turn trend."""
from PySide6.QtCore import QPointF, QRectF, Qt
from PySide6.QtGui import QColor, QFont, QPainterPath, QPen, QPolygonF

R = 158  # logical pixels
WHITE, CYAN, MAGENTA = QColor("#ffffff"), QColor("#28e0ff"), QColor("#ff3cf0")
AMBER, RED = QColor("#ffb400"), QColor("#ff2020")
CENTER = Qt.AlignmentFlag.AlignCenter
TREND_S = 6          # the trend arc shows where the heading will be in six seconds
TREND_MAX = 24       # degrees shown
STANDARD_RATE = 3.0  # deg/s


def font(px, bold=False):
    f = QFont("Segoe UI")
    f.setPixelSize(px)
    if bold:
        f.setWeight(QFont.Weight.DemiBold)
    return f


def three_digits(deg):
    return f"{(round(deg) - 1) % 360 + 1:03d}"


def draw(g, hdg, turn, bug, free, alpha=235, boxes=True, source="MAG", track=None):
    """Draw around the painter's origin. hdg None: not trustworthy, so no rose."""
    g.save()
    g.setPen(QPen(QColor(255, 255, 255, 45), 1.5))
    g.setBrush(QColor(8, 12, 18, alpha))
    g.drawEllipse(QPointF(0, 0), R + 1, R + 1)
    if hdg is None:
        _failed(g)
    else:
        _rose(g, hdg)
        _bug(g, bug - hdg)
        if track is not None:
            _track(g, track - hdg)
        _trend(g, turn)
    _aircraft(g)
    _boxes(g, hdg, bug, free, boxes, source)
    g.restore()


def _rose(g, hdg):
    g.save()
    g.rotate(-hdg)
    for d in range(0, 360, 5):
        g.save()
        g.rotate(d)
        g.setPen(QPen(WHITE, 2.4 if d % 10 == 0 else 1.6))
        g.drawLine(QPointF(0, -R + 1), QPointF(0, -R + (16 if d % 10 == 0 else 9)))
        if d % 30 == 0:
            letter = {0: "N", 90: "E", 180: "S", 270: "W"}.get(d)
            g.setFont(font(25 if letter else 20, bool(letter)))
            g.drawText(QRectF(-25, -R + 17, 50, 30), CENTER, letter or str(d // 10))
        g.restore()
    g.restore()


def _bug(g, relative):
    g.save()
    g.rotate(relative)
    g.setPen(Qt.PenStyle.NoPen)
    g.setBrush(CYAN)
    g.drawPolygon(QPolygonF([QPointF(x, -R + y) for x, y in
                             ((-13, 0), (13, 0), (13, 11), (7, 11), (0, 3), (-7, 11), (-13, 11))]))
    g.restore()


def _track(g, relative):
    """Diamond: direction of travel over the ground."""
    g.save()
    g.rotate(relative)
    g.setPen(QPen(QColor("#000000"), 1))
    g.setBrush(MAGENTA)
    g.drawPolygon(QPolygonF([QPointF(0, -R - 1), QPointF(6, -R + 8), QPointF(0, -R + 17), QPointF(-6, -R + 8)]))
    g.restore()


def _trend(g, turn):
    g.setBrush(Qt.BrushStyle.NoBrush)
    g.setPen(QPen(WHITE, 2))
    for k in (-1, -0.5, 0.5, 1):  # half standard and standard rate
        g.save()
        g.rotate(k * STANDARD_RATE * TREND_S)
        g.drawLine(QPointF(0, -R - 3), QPointF(0, -R - (14 if abs(k) == 1 else 9)))
        g.restore()
    ahead = max(-TREND_MAX, min(TREND_MAX, turn * TREND_S))
    if abs(ahead) < 0.5:
        return
    r = R + 6
    g.setPen(QPen(MAGENTA, 5, Qt.PenStyle.SolidLine, Qt.PenCapStyle.FlatCap))
    g.drawArc(QRectF(-r, -r, 2 * r, 2 * r), 90 * 16, round(-ahead * 16))
    if abs(turn * TREND_S) > TREND_MAX:  # arrow: faster than the scale shows
        g.save()
        g.rotate(ahead)
        s = 1 if ahead > 0 else -1
        g.setPen(Qt.PenStyle.NoPen)
        g.setBrush(MAGENTA)
        g.drawPolygon(QPolygonF([QPointF(0, -r - 7), QPointF(12 * s, -r), QPointF(0, -r + 7)]))
        g.restore()


def _aircraft(g):
    half = ((0, -23), (3, -17), (3, -6), (22, 5), (22, 9), (3, 4), (3, 15), (9, 20), (9, 23), (0, 20))
    path = QPainterPath(QPointF(*half[0]))
    for x, y in half[1:]:
        path.lineTo(x, y)
    for x, y in reversed(half[:-1]):
        path.lineTo(-x, y)
    g.setPen(Qt.PenStyle.NoPen)
    g.setBrush(WHITE)
    g.drawPath(path)


def _boxes(g, hdg, bug, free, sides, source):
    g.setPen(Qt.PenStyle.NoPen)
    g.setBrush(WHITE)
    g.drawPolygon(QPolygonF([QPointF(0, -R + 1), QPointF(-8, -R - 15), QPointF(8, -R - 15)]))
    box = QRectF(-39, -R - 47, 78, 32)
    g.setPen(QPen(QColor("#8a93a0"), 1.5))
    g.setBrush(QColor("#000000"))
    g.drawRoundedRect(box, 4, 4)
    g.setPen(WHITE if hdg is not None else AMBER)
    g.setFont(font(25, True))
    g.drawText(box, CENTER, three_digits(hdg) + "°" if hdg is not None else "---")
    if not sides:
        return
    for x, title, text, c in ((-300, "HDG BUG", three_digits(bug) + "°", CYAN),
                              (190, "SOURCE", "FREE GYRO" if free else source,
                               WHITE if source == "MAG" and not free else AMBER)):
        side_box(g, x, -R - 40, title, text, c)


def side_box(g, x, y, title, text, color):
    g.setPen(Qt.PenStyle.NoPen)
    g.setBrush(QColor(8, 12, 18, 235))
    g.drawRoundedRect(QRectF(x, y, 110, 48), 5, 5)
    g.setPen(QColor("#9aa3b0"))
    g.setFont(font(12))
    g.drawText(QRectF(x, y + 2, 110, 16), CENTER, title)
    g.setPen(color)
    g.setFont(font(20 if len(text) < 6 else 16, True))
    g.drawText(QRectF(x, y + 18, 110, 28), CENTER, text)


def _failed(g):
    g.setPen(QPen(RED, 5))
    g.drawLine(QPointF(-105, -105), QPointF(105, 105))
    g.drawLine(QPointF(105, -105), QPointF(-105, 105))
    g.setPen(Qt.PenStyle.NoPen)
    g.setBrush(QColor("#0a0d12"))
    g.drawRect(QRectF(-62, 34, 124, 36))
    g.setPen(RED)
    g.setFont(font(24, True))
    g.drawText(QRectF(-62, 34, 124, 36), CENTER, "HDG FAIL")

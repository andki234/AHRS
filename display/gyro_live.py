# SPDX-License-Identifier: GPL-3.0-or-later
"""Live gyro window. Usage: .venv/Scripts/python display/gyro_live.py [COM12]"""
import argparse
import math
import sys
import threading
import time
from collections import deque

from ahrs_link import ACC_G, GYRO_DPS, Health, Mag, Raw, Reader, heading
from PySide6.QtCore import QPointF, QRectF, Qt, QTimer
from PySide6.QtGui import QColor, QFont, QPainter, QPen, QPolygonF
from PySide6.QtWidgets import QApplication, QWidget
from qt_garbage import collect_in_this_thread

SPAN_S = 10.0
SCALES = (5, 10, 25, 50, 100, 250, 500)
SURFACE, LINE = QColor("#191919"), QColor("#3987e5")
INK, MUTED, GRID = QColor("#ffffff"), QColor("#c3c2b7"), QColor("#383835")
WARN = QColor("#fab219")


class Store:
    def __init__(self):
        self.lock = threading.Lock()
        self.points = deque(maxlen=int(SPAN_S * 440))  # (sample number, x, y, z in deg/s)
        self.acc = (0.0, 0.0, 0.0)
        self.mag = None  # smoothed, gauss
        self.last_mag = 0.0
        self.mag_calibrated = False
        self.health = None
        self.last_raw = 0.0

    def packet(self, p):
        with self.lock:
            if isinstance(p, Raw):
                if self.points and p.first <= self.points[-1][0]:
                    self.points.clear()  # the board restarted
                for i, s in enumerate(p.samples):
                    self.points.append((p.first + i, *(v * GYRO_DPS for v in s[:3])))
                    self.acc = tuple(a + 0.02 * (v * ACC_G - a) for a, v in zip(self.acc, s[3:], strict=True))
                self.last_raw = time.monotonic()
            elif isinstance(p, Mag):
                if p.ok:
                    new = (p.x, p.y, p.z)
                    self.mag_calibrated = bool(p.calibrated)
                    self.mag = tuple(m + 0.1 * (v - m) for m, v in zip(self.mag, new, strict=True)) if self.mag else new
                    self.last_mag = time.monotonic()
                else:
                    self.mag = None
            elif isinstance(p, Health):
                self.health = p


class GyroWindow(QWidget):
    def __init__(self, store, reader):
        super().__init__()
        self.store, self.reader = store, reader
        self.scale, self.shrink_at = 10, 0.0
        self.mouse_x = None
        self.setMouseTracking(True)
        self.setWindowTitle("AHRS: live gyro")
        self.resize(1100, 620)
        self.timer = QTimer(self, timeout=self.update)
        self.timer.start(33)

    def mouseMoveEvent(self, e):
        self.mouse_x = e.position().x()

    def leaveEvent(self, _):
        self.mouse_x = None

    def pick_scale(self, pts):
        peak = max((abs(v) for p in pts for v in p[1:]), default=0)
        want = next((s for s in SCALES if s >= peak * 1.1), SCALES[-1])
        now = time.monotonic()
        if want >= self.scale:
            self.scale, self.shrink_at = want, now + 2
        elif now > self.shrink_at:
            self.scale = want

    def paintEvent(self, _):
        with self.store.lock:
            pts, acc, h = list(self.store.points), self.store.acc, self.store.health
            fresh = time.monotonic() - self.store.last_raw < 0.2
            mag = self.store.mag if time.monotonic() - self.store.last_mag < 0.5 else None
        self.pick_scale(pts)
        g = QPainter(self)
        g.setRenderHint(QPainter.RenderHint.Antialiasing)
        g.fillRect(self.rect(), SURFACE)
        w, height = self.width(), self.height()
        left, right, top, bottom = 56, w - 400, 44, height - 62
        row = (bottom - top) / 3
        rate = h.rate_hz if h and h.rate_hz > 0 else 416.0
        small, big = QFont("Segoe UI", 10), QFont("Segoe UI", 22, QFont.Weight.DemiBold)

        g.setFont(small)
        if fresh:
            g.setPen(MUTED)
            g.drawText(14, 26, f"Turn rate per axis, °/s. Last {SPAN_S:.0f} s from {self.reader.status}")
        else:
            g.setPen(WARN)
            why = self.reader.status
            if h and not h.imu_ok:
                found = [f"0x{a:02x}" for a in h[3:7] if a]
                why = "sensor not answering; I2C devices found: " + (", ".join(found) or "none")
            g.drawText(14, 26, f"⚠ NO DATA: {why}")

        hover = None
        if self.mouse_x is not None and left <= self.mouse_x <= right and pts:
            want = pts[-1][0] - (right - self.mouse_x) / (right - left) * SPAN_S * rate
            hover = min(pts, key=lambda p: abs(p[0] - want))

        for i, name in enumerate("XYZ"):
            r = QRectF(left, top + i * row + 6, right - left, row - 12)
            mid, k = r.center().y(), r.height() / 2 / self.scale
            g.setFont(small)
            for v in (-self.scale, 0, self.scale):
                y = mid - v * k
                g.setPen(QPen(GRID, 1))
                g.drawLine(QPointF(left, y), QPointF(right, y))
                g.setPen(MUTED)
                g.drawText(QRectF(0, y - 9, left - 8, 18), Qt.AlignmentFlag.AlignRight | Qt.AlignmentFlag.AlignVCenter,
                           f"{v:g}")
            if pts:
                last = pts[-1][0]
                dx = (right - left) / (SPAN_S * rate)
                line = QPolygonF([QPointF(right - (last - p[0]) * dx, mid - p[i + 1] * k) for p in pts
                                  if (last - p[0]) * dx <= right - left])
                g.setPen(QPen(LINE if fresh else MUTED, 2))
                g.drawPolyline(line)
                if hover:
                    x = right - (last - hover[0]) * dx
                    g.setPen(QPen(MUTED, 1))
                    g.drawLine(QPointF(x, r.top()), QPointF(x, r.bottom()))
            g.setPen(INK)
            g.setFont(QFont("Segoe UI", 11, QFont.Weight.DemiBold))
            g.drawText(QPointF(right + 20, mid - 22), f"{name} axis")
            g.setFont(big)
            value = hover[i + 1] if hover else sum(p[i + 1] for p in pts[-40:]) / max(1, len(pts[-40:]))
            g.drawText(QPointF(right + 20, mid + 12), f"{value:+.1f}" if fresh or hover else "---")
            g.setFont(small)
            g.setPen(MUTED)
            g.drawText(QPointF(right + 20, mid + 32), f"{(hover[0] - pts[-1][0]) / rate:.2f} s" if hover else "°/s now")

        self.compass(g, QRectF(w - 240, 60, 210, 210), acc, mag if fresh else None)
        g.setFont(small)
        g.setPen(MUTED)
        g.drawText(left, height - 34, f"{-SPAN_S:.0f} s")
        g.drawText(QRectF(right - 60, height - 48, 60, 18), Qt.AlignmentFlag.AlignRight, "now")
        d = self.reader.decoder
        foot = f"Accel g:  X {acc[0]:+.2f}  Y {acc[1]:+.2f}  Z {acc[2]:+.2f}"
        if h:
            foot += (f"    {h.temp_c:.1f} °C    {h.rate_hz:.0f} Hz    sensor errors "
                     f"{h.i2c_errors + h.overruns + h.pair_errors}    lost packets {d.lost + d.bad}")
        g.drawText(14, height - 12, foot)
        g.end()

    def compass(self, g, r, acc, mag):
        """Compass rose that turns under a fixed pointer; the pointer is the board's Y arrow."""
        hdg = heading(acc, mag) if mag else None
        c, rad = r.center(), r.width() / 2
        g.setPen(QPen(GRID, 2))
        g.setBrush(Qt.BrushStyle.NoBrush)
        g.drawEllipse(c, rad, rad)
        small = QFont("Segoe UI", 11, QFont.Weight.DemiBold)
        g.setFont(small)
        if hdg is not None:
            for a in range(0, 360, 30):
                g.save()
                g.translate(c)
                g.rotate(a - hdg)
                g.setPen(QPen(MUTED, 2))
                g.drawLine(QPointF(0, -rad), QPointF(0, -rad + (12 if a % 90 == 0 else 7)))
                if a % 90 == 0:
                    g.setPen(INK)
                    g.drawText(QRectF(-20, -rad + 14, 40, 20), Qt.AlignmentFlag.AlignCenter, "NESW"[a // 90])
                g.restore()
            g.setPen(Qt.PenStyle.NoPen)
            g.setBrush(LINE)
            g.drawPolygon(QPolygonF([QPointF(c.x(), r.top() + 2), QPointF(c.x() - 8, r.top() - 14),
                                     QPointF(c.x() + 8, r.top() - 14)]))
        g.setPen(INK if hdg is not None else WARN)
        g.setFont(QFont("Segoe UI", 26, QFont.Weight.DemiBold))
        g.drawText(r, Qt.AlignmentFlag.AlignCenter, f"{round(hdg) % 360:03d}°" if hdg is not None else "---")
        g.setFont(QFont("Segoe UI", 10))
        g.setPen(MUTED)
        lines = ["Compass, magnetic" + ("" if self.store.mag_calibrated else ", not calibrated")]
        if mag:
            lines += [f"X {mag[0]:+.3f}  Y {mag[1]:+.3f}  Z {mag[2]:+.3f} gauss",
                      f"Field strength {math.hypot(*mag):.3f} gauss"]
        else:
            lines += ["⚠ No compass data"]
        for i, t in enumerate(lines):
            g.drawText(QRectF(r.left() - 30, r.bottom() + 14 + 20 * i, r.width() + 60, 20),
                       Qt.AlignmentFlag.AlignCenter, t)


def main():
    a = argparse.ArgumentParser()
    a.add_argument("port", nargs="?", help="default: find the board")
    a.add_argument("--shot", help="save a picture of the window after 6 s and quit")
    args = a.parse_args()
    app = QApplication(sys.argv[:1])
    collect_in_this_thread(app)
    store = Store()
    reader = Reader(args.port, store.packet)
    reader.start()
    win = GyroWindow(store, reader)
    win.show()
    if args.shot:
        def shot():
            win.grab().save(args.shot)
            h = store.health
            print(store.mag, store.acc, heading(store.acc, store.mag) if store.mag else None)
            print(h, "bad", reader.decoder.bad, "lost", reader.decoder.lost, "points", len(store.points), reader.status)
            app.quit()
        QTimer.singleShot(6000, shot)
    sys.exit(app.exec())


if __name__ == "__main__":
    main()

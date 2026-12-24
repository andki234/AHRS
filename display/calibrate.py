# SPDX-License-Identifier: GPL-3.0-or-later
"""Guided calibration of accelerometer and compass. Also in the settings of the display.
Started from here it needs the port for itself: close the other AHRS windows first.
Usage: .venv/Scripts/python display/calibrate.py [COM12]"""
import argparse
import math
import sys
import threading
import time

import calib_math as cm
from ahrs_link import ACC_G, GYRO_DPS, SET_CALIB, Calib, Mag, Raw, Reader, encode, pack_calib, unpack_calib
from PySide6.QtCore import QTimer
from PySide6.QtWidgets import QApplication, QHBoxLayout, QLabel, QProgressBar, QPushButton, QVBoxLayout, QWidget
from qt_garbage import collect_in_this_thread

CHUNK = 125         # samples, 0.3 s
CHUNKS = 5          # 1.5 s of holding still
MAX_TURN_DPS = 18   # peak to peak within a chunk: a steady hand is fine
MAX_SHAKE_G = 0.15
MAX_WANDER_G = 0.05 # between chunks
CHECKS = 2          # extra tilted positions that are not used in the fit
MAX_CHECK_G = 0.015
CELLS_NEEDED = 20   # of 24 directions
MAG_POINTS = 400
MAX_SPREAD = 0.05
SIDES = [
    ((2, 1), "Flat, parts side UP"), ((2, -1), "Flat, parts side DOWN"),
    ((0, 1), "On edge, X arrow pointing UP"), ((0, -1), "On edge, X arrow pointing DOWN"),
    ((1, 1), "On edge, Y arrow pointing UP"), ((1, -1), "On edge, Y arrow pointing DOWN"),
]
IDENTITY = [1.0, 0, 0, 0, 1.0, 0, 0, 0, 1.0]


class Session:
    """The steps, without any screen. Fed from the reader thread."""

    def __init__(self, first="accel"):
        self.first = first  # "mag" = compass only
        self.lock = threading.RLock()
        self.board = None  # calibration the board reports
        self.last_data = -1e9
        self.restart()

    def restart(self):
        with self.lock:
            self.step = self.first
            self.window, self.held = [], []
            self.live = "Waiting for the sensor"
            self.hold = 0.0  # 0 to 1
            self.captures = 0
            self.sides, self.checks = {}, []
            self.accel = self.accel_error = self.mag = self.spread = None
            self.mag_points, self.cells = [], set()
            self.message = ""

    def packet(self, p):
        with self.lock:
            if isinstance(p, Calib):
                self.board = p
            elif isinstance(p, Raw):
                self.last_data = time.monotonic()
                self.window += p.samples
                if len(self.window) >= CHUNK:
                    chunk, self.window = self.window, []
                    if self.step in ("accel", "check"):
                        self.position(chunk)
            elif isinstance(p, Mag) and p.ok and self.step == "mag":
                self.mag_sample([p.raw_x, p.raw_y, p.raw_z])

    def position(self, chunk):
        """Follow the sensor's position, and capture it when it has been held still long enough."""
        columns = list(zip(*chunk, strict=True))
        a = [sum(c) / len(c) * ACC_G for c in columns[3:]]
        turn = max(max(c) - min(c) for c in columns[:3]) * GYRO_DPS
        shake = max(max(c) - min(c) for c in columns[3:]) * ACC_G
        axis = max(range(3), key=lambda i: abs(a[i]))
        side = axis, 1 if a[axis] > 0 else -1
        upright = abs(a[axis]) > 0.92 * math.hypot(*a)
        where = dict(SIDES)[side] if upright else "tilted, between two sides"
        if turn > MAX_TURN_DPS or shake > MAX_SHAKE_G or (self.held and math.dist(a, self.held[0]) > MAX_WANDER_G):
            self.held, self.hold = [], 0.0
            self.live = f"Moving. Now: {where}"
            return
        if self.step == "accel" and side in self.sides and upright:
            self.held, self.hold = [], 0.0
            self.live = f"Done: {where}. Turn it to another side."
            return
        self.held.append(a)
        self.hold = len(self.held) / CHUNKS
        self.live = f"Hold still. Now: {where}"
        if len(self.held) < CHUNKS:
            return
        a = [sum(c) / len(c) for c in zip(*self.held, strict=True)]
        self.held, self.hold = [], 0.0
        before = len(self.sides) + len(self.checks)
        self.capture(a, side, upright)
        self.captures += len(self.sides) + len(self.checks) > before

    def capture(self, a, side, upright):
        if self.step == "accel":
            if not upright:
                self.message = "Too tilted. Turn it until one side points more straight up."
                return
            self.message = ""
            self.sides.setdefault(side, a)
            if len(self.sides) == 6:
                try:
                    self.accel = cm.fit_accel(list(self.sides.values()))
                    self.step = "check"
                except ValueError as e:
                    self.sides.clear()
                    self.message = f"Could not calculate: {e}. Please do the six sides again."
            return
        if upright:
            self.message = "Lean it at an angle, about halfway between flat and upright."
            return
        if any(math.dist(a, c) < 0.5 for c in self.checks):
            self.message = "Good. Now lean it in a clearly different direction."
            return
        self.message = ""
        self.checks.append(a)
        if len(self.checks) == CHECKS:
            self.accel_error = max(abs(math.hypot(*cm.apply_accel(*self.accel, c)) - 1) for c in self.checks)
            if self.accel_error > MAX_CHECK_G:
                error = self.accel_error
                self.restart()
                self.message = (f"The check was {error * 1000:.0f} mg off. "
                                "Please do the six sides again, keeping it very still.")
            else:
                self.step = "mag"

    def mag_sample(self, m):
        # Only new directions count, so resting does not outweigh turning
        if self.mag_points and math.dist(m, self.mag_points[-1]) < 0.02:
            return
        self.mag_points.append(m)
        n = len(self.mag_points)
        if n < 60 or n % 20:
            return
        try:
            offset, matrix, spread = cm.fit_mag(self.mag_points)
        except ValueError:
            return
        self.cells = {cm.direction_cell(cm.apply_mag(offset, matrix, p)) for p in self.mag_points}
        self.spread = spread
        if n >= MAG_POINTS and len(self.cells) >= CELLS_NEEDED:
            if spread > MAX_SPREAD:
                self.message = (f"The field varied by {spread * 100:.0f} %. Move further from the computer, "
                                "steel and magnets, then turn the sensor again.")
                self.mag_points, self.cells = [], set()
            else:
                self.mag, self.message = (offset, matrix), ""
                self.step = "done"

    def result(self):
        """New values, keeping what the board has for a part that was skipped."""
        old = self.board or Calib(0, 0, [0.0] * 3, [1.0] * 3, [0.0] * 3, IDENTITY)
        c = old
        if self.accel:
            c = c._replace(acc_ok=1, acc_offset=self.accel[0], acc_scale=self.accel[1])
        if self.mag:
            c = c._replace(mag_ok=1, mag_offset=self.mag[0], mag_matrix=self.mag[1])
        return unpack_calib(pack_calib(c))  # rounded exactly as the board stores it


class Window(QWidget):
    def __init__(self, session, reader, on_close=None):
        super().__init__()
        self.s, self.reader, self.on_close = session, reader, on_close
        self.sent = self.sent_at = None
        self.setWindowTitle("AHRS calibration")
        self.resize(720, 560)
        self.setStyleSheet("QWidget{background:#191919;color:#fff;font:12pt 'Segoe UI'}"
                           "QPushButton{background:#2a5fa8;padding:9px 16px;border-radius:5px}"
                           "QPushButton:disabled{background:#333;color:#888}"
                           "QProgressBar{border:1px solid #555;height:20px;text-align:center}"
                           "QProgressBar::chunk{background:#3987e5}")
        self.title, self.what, self.detail, self.note = (QLabel(wordWrap=True) for _ in range(4))
        self.title.setStyleSheet("color:#c3c2b7")
        self.what.setStyleSheet("font:600 21pt 'Segoe UI'")
        self.note.setStyleSheet("color:#fab219")
        self.live = QLabel(wordWrap=True)
        self.live.setStyleSheet("font:600 14pt 'Segoe UI';color:#8fc0ff")
        self.hold = QProgressBar(textVisible=False)
        self.heard = 0
        self.bar = QProgressBar()
        self.skip = QPushButton("Skip this part", clicked=self.on_skip)
        self.again = QPushButton("Start over", clicked=self.on_again)
        self.save = QPushButton("Save to board", clicked=self.on_save)
        buttons = QHBoxLayout()
        for b in (self.again, self.skip, self.save):
            buttons.addWidget(b)
        box = QVBoxLayout(self)
        for w in (self.title, self.what, self.live, self.hold, self.note, self.detail, self.bar):
            box.addWidget(w)
        box.addStretch()
        box.addLayout(buttons)
        self.timer = QTimer(self, timeout=self.refresh)
        self.timer.start(100)
        self.refresh()

    def closeEvent(self, e):
        self.timer.stop()
        if self.on_close:
            self.on_close()
        super().closeEvent(e)

    def on_skip(self):
        with self.s.lock:
            if self.s.step in ("accel", "check"):
                self.s.accel, self.s.step, self.s.message = None, "mag", ""
            elif self.s.step == "mag":
                self.s.step, self.s.message = "done", ""

    def on_again(self):
        self.sent = None
        self.s.restart()

    def on_save(self):
        self.sent, self.sent_at = self.s.result(), time.monotonic()
        self.reader.outbox.append(encode(SET_CALIB, pack_calib(self.sent)))

    def refresh(self):
        s = self.s
        with s.lock:
            step, note = s.step, s.message
            sides, checks, cells = dict(s.sides), len(s.checks), len(s.cells)
            points, board = len(s.mag_points), s.board
            live, hold, captures = s.live, s.hold, s.captures
        titles = {"accel": "Step 1 of 3: accelerometer, six sides", "check": "Step 2 of 3: check",
                  "mag": "Step 3 of 3: compass", "done": "Finished"}
        self.title.setText(titles[step])
        if captures > self.heard:
            QApplication.beep()
        self.heard = captures
        for w in (self.live, self.hold):
            w.setVisible(step in ("accel", "check"))
        self.live.setText(live)
        self.hold.setValue(int(100 * hold))
        self.skip.setVisible(step != "done")
        self.save.setVisible(step == "done")
        self.bar.setVisible(step != "done")
        if step == "accel":
            left = [text for key, text in SIDES if key not in sides]
            self.what.setText(left[0] if left else "")
            self.detail.setText("Holding it in your hand is fine. Keep each side still until it beeps, "
                                "about 2 seconds. Any order.\n\n"
                                + "\n".join(("✓  " if k in sides else "○  ") + t for k, t in SIDES))
            self.bar.setRange(0, 6)
            self.bar.setValue(len(sides))
        elif step == "check":
            self.what.setText("Lean it at an angle, for example against a book")
            self.detail.setText("Keep it still until it beeps, then do it once more in a different direction.")
            self.bar.setRange(0, CHECKS)
            self.bar.setValue(checks)
        elif step == "mag":
            self.what.setText("Turn it slowly in every direction")
            self.detail.setText("Move at least 30 cm away from the computer, phones, steel and magnets.\n"
                                "Roll it all the way round, end over end, and turn it like a compass. "
                                "It takes about a minute.\n\n"
                                f"Directions covered: {cells} of 24 ({CELLS_NEEDED} needed)")
            self.bar.setRange(0, 100)
            self.bar.setValue(int(50 * min(1, points / MAG_POINTS) + 50 * min(1, cells / CELLS_NEEDED)))
        else:
            self.finished(board)
        if time.monotonic() - s.last_data > 0.5:
            note = f"No sensor data: {self.reader.status}"
        self.note.setText("⚠ " + note if note else "")

    def finished(self, board):
        s, lines = self.s, []
        if s.accel:
            o = ", ".join(f"{v * 1000:+.0f}" for v in s.accel[0])
            lines.append(f"Accelerometer: offset {o} mg. Check error {s.accel_error * 1000:.1f} mg.")
        else:
            lines.append("Accelerometer: skipped, the board keeps what it has.")
        if s.mag:
            o = ", ".join(f"{v:+.2f}" for v in s.mag[0])
            lines.append(f"Compass: offset {o} gauss. Remaining variation {s.spread * 100:.1f} %.")
        else:
            lines.append("Compass: skipped, the board keeps what it has.")
        self.detail.setText("\n".join(lines))
        if self.sent and board == self.sent:
            self.what.setText("Saved on the board")
            old = [name for name, new in (("level", s.accel), ("heading sync", s.mag)) if new]
            self.detail.setText("\n".join([*lines, "", f"Check {' and '.join(old)} in the display settings: "
                                           "an old correction does not fit the new calibration."]))
        elif self.sent and time.monotonic() - self.sent_at > 3:
            self.what.setText("NOT saved")
            self.note.setText("⚠ Lay the sensor still for a few seconds and save again.")
        elif self.sent:
            self.what.setText("Saving…")
        else:
            self.what.setText("Save the result?" if s.accel or s.mag else "Nothing to save")
        self.save.setEnabled(bool(board) and bool(s.accel or s.mag) and not (self.sent and board == self.sent))


def main():
    a = argparse.ArgumentParser()
    a.add_argument("port", nargs="?", help="default: find the board")
    a.add_argument("--shot", help="save a picture after 5 s and quit")
    args = a.parse_args()
    app = QApplication(sys.argv[:1])
    collect_in_this_thread(app)
    app.setStyle("Fusion")
    session = Session()
    reader = Reader(args.port, session.packet)
    reader.start()
    w = Window(session, reader)
    w.show()
    if args.shot:
        QTimer.singleShot(5000, lambda: (w.grab().save(args.shot), print(session.step, session.board, reader.status),
                                         app.quit()))
    sys.exit(app.exec())


if __name__ == "__main__":
    main()

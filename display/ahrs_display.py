# SPDX-License-Identifier: GPL-3.0-or-later
"""AHRS display. Usage: .venv/Scripts/python display/ahrs_display.py [COM12 | BT] [--gyro] [--gps-sim] [--sim]

BT: over Bluetooth instead of the cable.
Keys: P or LEVEL = present roll and pitch become zero (sensor still, on the table), Shift+P = clear,
Up/Down = brightness, F = full screen,
S or right click = settings (display style, brightness, level, heading sync, calibration),
H = heading bug to present heading,
M = GPS simulator on/off (starts over ESSP, steered by tilting the sensor),
G = heading gyro FREE/SLAVED, C (or the classic PUSH knob) = set the free gyro to the compass.
Mouse wheel: turns the card in FREE, otherwise moves the heading bug.
The sensor's Y arrow points forward and its parts side points up."""
import argparse
import faulthandler
import pathlib
import sys
import time
import traceback
from types import SimpleNamespace

import calibrate
import classic_panel
import glass_panel
import pfd_full
from ahrs_link import Reader
from demo_flight import DemoFlight
from gps_sim import wrap180
from heading_glass import AMBER, CENTER, font
from heading_gyro import HeadingGyro
from PySide6.QtCore import QRectF, QSettings, Qt, QTimer
from PySide6.QtGui import QColor, QPainter
from PySide6.QtWidgets import QApplication, QWidget
from qt_garbage import collect_in_this_thread
from settings_dialog import Settings
from soft_keys import KEYS_H, draw_keys, key_at
from state import State

KEYS = {"full": pfd_full.KEYS,  # soft keys at the bottom; the classic instruments have no heading bug
        "glass": ("BUG SYNC", "FREE", "SET CMPS", "GPS SIM", "LEVEL", "DIM", "BRIGHT", "SETTINGS"),
        "classic": ("FREE", "SET CMPS", "GPS SIM", "LEVEL", "DIM", "BRIGHT", "SETTINGS")}
STYLES = {"full": "Full screen glass", "glass": "Glass heading gyro", "classic": "Classic instruments"}

class Display(QWidget):
    STYLES = STYLES

    def __init__(self, state, source, sinks=()):
        super().__init__()
        self.state, self.source = state, source
        self.simulated = getattr(source, "simulated", False)
        self.sinks = sinks  # list of functions that get every packet from the board
        self.calibration = None
        self.settings = QSettings("ahs", "display")
        state.level = (float(self.settings.value("level_roll", 0.0)), float(self.settings.value("level_pitch", 0.0)))
        self.note, self.note_time = "", -1e9
        self.warned = set()
        self.brightness = float(self.settings.value("brightness", 1.0))
        state.heading_sync = float(self.settings.value("heading_sync", 0.0))
        self.setWindowTitle("AHRS")
        self.gyro = HeadingGyro()
        style = self.settings.value("display_style", "full")
        self.bug = float(self.settings.value("heading_bug", 360))
        self.show_style(style if style in STYLES else "full")
        self.timer = QTimer(self, timeout=self.update)
        self.timer.start(16)

    def keyPressEvent(self, e):
        k = e.key()
        if k == Qt.Key.Key_P:
            self.set_level(clear=bool(e.modifiers() & Qt.KeyboardModifier.ShiftModifier))
        elif k in (Qt.Key.Key_Up, Qt.Key.Key_Down):
            self.set_brightness(self.brightness + (0.1 if k == Qt.Key.Key_Up else -0.1))
        elif k == Qt.Key.Key_S:
            Settings(self).exec()
        elif k == Qt.Key.Key_C:
            self.gyro.align(*self.gyro_input())
        elif k == Qt.Key.Key_H:
            self.sync_bug()
        elif k == Qt.Key.Key_M:
            self.set_gps_sim(not self.state.gps)
        elif k == Qt.Key.Key_G:
            self.gyro.toggle(*self.gyro_input())
        elif k == Qt.Key.Key_F:
            self.showNormal() if self.isFullScreen() else self.showFullScreen()
        elif k == Qt.Key.Key_Escape and self.isFullScreen():
            self.showNormal()

    def set_level(self, clear=False):
        if clear:
            self.state.clear_level()
        self.note, self.note_time = "" if clear else self.state.set_level() or "", time.monotonic()
        self.settings.setValue("level_roll", self.state.level[0])
        self.settings.setValue("level_pitch", self.state.level[1])

    def message(self):
        """Why something was refused, for three seconds."""
        return self.note if time.monotonic() - self.note_time < 3 else ""

    def level_text(self):
        roll, pitch = self.state.level
        return self.message() or (f"LEVEL {roll:+.0f}°/{pitch:+.0f}°" if max(abs(roll), abs(pitch)) > 0.05 else "")

    def calibrate(self, first):
        """Open the calibration window. It shares the port with the display, which keeps running."""
        if self.calibration:
            self.calibration.raise_()
            return
        if not getattr(self.source, "can_send", True):
            self.note, self.note_time = "CALIBRATE: USE THE CABLE", time.monotonic()
            return
        session = calibrate.Session(first)

        def closed():
            self.sinks.remove(session.packet)
            self.calibration = None
        self.sinks.append(session.packet)
        self.calibration = calibrate.Window(session, self.source, closed)
        self.calibration.show()

    def closeEvent(self, e):
        if self.calibration:
            self.calibration.close()
        super().closeEvent(e)

    def sync_text(self):
        return f"HDG SYNC {self.state.heading_sync:+.0f}°" if abs(self.state.heading_sync) > 0.05 else ""

    def heading_note(self, hdg):
        """Where the heading comes from and what is wrong with it."""
        if hdg is None:
            return "NO HEADING"
        if self.state.gps:
            return "HDG SIM"
        if not self.state.mag_calibrated:
            return "HDG NOT CALIBRATED"
        return "HDG MAG" if self.state.heading_proved() else "HDG NOT PROVED"

    def sync_heading(self, direction):
        """The sensor points in this direction now; None removes the correction."""
        compass = self.state.compass()
        if direction is not None and compass is None:
            return
        self.state.heading_sync = 0.0 if direction is None else wrap180(direction - compass)
        self.settings.setValue("heading_sync", self.state.heading_sync)
        if self.gyro.free:
            self.gyro.align(*self.gyro_input())

    def set_gps_sim(self, on):
        """Not remembered: the display always starts without made-up data."""
        if self.simulated or on == bool(self.state.gps):
            return
        self.state.simulate_gps(on)
        self.gyro.align(*self.gyro_input())

    def set_brightness(self, v):
        self.brightness = min(1.0, max(0.2, v))
        self.settings.setValue("brightness", self.brightness)

    def set_style(self, style):
        self.show_style(style)
        self.settings.setValue("display_style", style)

    def show_style(self, style):
        """Change the style without remembering it."""
        self.gyro_style = style
        self.logical = {"full": (pfd_full.W, pfd_full.H), "glass": (glass_panel.W, glass_panel.H_ALL + KEYS_H),
                        "classic": (2 * classic_panel.CELL, 2 * classic_panel.CELL + KEYS_H)}[style]
        if not (self.isFullScreen() or self.isMaximized()):
            self.resize(*{"full": (1024, 768), "glass": (590, 837), "classic": (800, 834)}[style])

    def to_logical(self, pos):
        w, h = self.logical
        s = min(self.width() / w, self.height() / h)
        return (pos.x() - (self.width() - w * s) / 2) / s, (pos.y() - (self.height() - h * s) / 2) / s

    def unusual(self):
        att = self.state.view()[1]
        return bool(att) and pfd_full.unusual(att.roll, att.pitch)

    def sync_bug(self):
        _, att, hdg, *_ = self.state.view()
        shown = self.gyro.heading(att.gyro_yaw if att else None, self.state.epoch, hdg)
        if shown is not None:
            self.bug = round(shown) % 360
            self.settings.setValue("heading_bug", self.bug)

    def soft_key(self, name):
        {"BUG SYNC": self.sync_bug, "GPS SIM": lambda: self.set_gps_sim(not self.state.gps),
         "FREE": lambda: self.gyro.toggle(*self.gyro_input()),
         "LEVEL": self.set_level, "SET CMPS": lambda: self.gyro.align(*self.gyro_input()),
         "DIM": lambda: self.set_brightness(self.brightness - 0.1),
         "BRIGHT": lambda: self.set_brightness(self.brightness + 0.1),
         "SETTINGS": lambda: Settings(self).exec()}[name]()

    def contextMenuEvent(self, _):
        Settings(self).exec()

    def gyro_input(self):
        _, att, hdg, *_ = self.state.view()
        return att.gyro_yaw if att else None, self.state.epoch, hdg

    def on_knob(self, pos):
        x, y = self.to_logical(pos)
        return self.gyro.on_knob(x - classic_panel.DG_X, y - classic_panel.DG_Y)

    def mousePressEvent(self, e):
        if e.button() != Qt.MouseButton.LeftButton:
            return
        w, h = self.logical
        name = key_at(*self.to_logical(e.position()), KEYS[self.gyro_style], w, h - KEYS_H)
        if name:
            if not (self.gyro_style == "full" and self.unusual()):  # the full screen hides its keys then
                self.soft_key(name)
        elif self.gyro_style == "classic" and self.on_knob(e.position()):
            self.gyro.align(*self.gyro_input())

    def wheelEvent(self, e):
        steps = e.angleDelta().y() / 120
        if self.gyro.free:
            self.gyro.turn(steps)
        elif self.gyro_style != "classic":
            self.bug = (self.bug + steps) % 360
            self.settings.setValue("heading_bug", self.bug)

    def view(self):
        """Everything that a style needs for one picture."""
        status, att, hdg, speed, alt = self.state.view()
        sim = bool(self.state.gps)
        gps = self.state.gps or self.state.navigation()
        detail = {"ALIGN": "Keep the sensor still", "FAIL": "Sensor not answering"}.get(status, self.source.status)
        level, sync = self.level_text(), self.sync_text()
        mode = "SIMULATION" if self.simulated else "GPS SIMULATION" if sim else ""
        return SimpleNamespace(
            status=status, detail=detail, att=att, hdg=hdg, speed=speed, alt=alt, bug=self.bug, gyro=self.gyro,
            shown=self.gyro.heading(att.gyro_yaw if att else None, self.state.epoch, hdg), free=self.gyro.free,
            level_text=level, sync_text=sync, heading_note=self.heading_note(hdg),
            notes=[text for text in (mode, level, sync) if text], clock=time.strftime("%H:%M:%S"),
            calibrated=self.state.mag_calibrated, proved=self.state.heading_proved(),
            unusual=bool(att) and pfd_full.unusual(att.roll, att.pitch), gps=gps, sim=sim, demo=self.simulated,
            satellites=self.state.satellites())

    def paintEvent(self, _):
        v = self.view()
        g = QPainter(self)
        g.setRenderHint(QPainter.RenderHint.Antialiasing)
        g.fillRect(self.rect(), Qt.GlobalColor.black)
        w, h = self.logical
        s = min(self.width() / w, self.height() / h)
        g.translate((self.width() - w * s) / 2, (self.height() - h * s) / 2)
        g.scale(s, s)
        if self.gyro_style == "full":
            g.setClipRect(QRectF(0, 0, w, h))
        {"full": pfd_full, "glass": glass_panel, "classic": classic_panel}[self.gyro_style].draw(g, v)
        g.setClipping(False)
        if self.gyro_style != "full":  # the full screen draws its own keys
            draw_keys(g, {"FREE": v.free, "GPS SIM": v.sim}, KEYS[self.gyro_style], w, h - KEYS_H)
        if self.brightness < 1.0:
            g.fillRect(QRectF(0, 0, w, h), QColor(0, 0, 0, int(255 * (1 - self.brightness))))
        self.warn(g, v.status, w)  # last, so that alarms are never dimmed
        g.end()

    def warn(self, g, status, width):
        decoder = getattr(self.source, "decoder", None)
        alarms = self.state.alarms(decoder.lost + decoder.bad if decoder else 0)
        now = {*alarms, *({status} if status in ("FAIL", "NO DATA") else ())}
        if now - self.warned:
            QApplication.beep()
        self.warned = now
        g.setFont(font(15, True))
        # Just below the aircraft symbol
        x, y = {"full": (pfd_full.CX, 316), "glass": (width / 2, 310),
                "classic": (1.5 * classic_panel.CELL, classic_panel.CELL / 2 + 24)}[self.gyro_style]
        if len(alarms) > 3:
            alarms[2:] = [f"+ {len(alarms) - 2} MORE FAULTS"]
        for i, text in enumerate(alarms):
            box = QRectF(x - 110, y + 27 * i, 220, 25)
            g.fillRect(box, AMBER)
            g.setPen(Qt.GlobalColor.black)
            g.drawText(box, CENTER, text)

def trace_crashes():
    """A crash inside Python or a library leaves no message. Write where every thread was to recordings/crash.txt."""
    path = pathlib.Path(__file__).resolve().parents[1] / "recordings" / "crash.txt"
    path.parent.mkdir(exist_ok=True)
    file = path.open("a", encoding="utf-8")  # stays open until the end: it must be ready in the crash itself
    print(time.strftime("started %Y-%m-%d %H:%M:%S"), sys.version, file=file, flush=True)
    faulthandler.enable(file)


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("port", nargs="?", help="COM port, or BT for Bluetooth; default: find the board on a cable")
    a.add_argument("--sim", action="store_true", help="simulated flight, no hardware")
    a.add_argument("--gps-sim", action="store_true", help="start with the GPS simulator on")
    a.add_argument("--gyro", action="store_true", help="also open the live gyro window")
    a.add_argument("--style", choices=tuple(STYLES), help="display style for this run only")
    a.add_argument("--shot", help="save a picture after 4 s and quit")
    args = a.parse_args()
    trace_crashes()
    app = QApplication(sys.argv[:1])
    collect_in_this_thread(app)
    state, windows = State(), []
    sinks = [state.packet]
    if args.gyro and not args.sim:
        import gyro_live
        store = gyro_live.Store()
        sinks.append(store.packet)
    if args.sim:
        source = DemoFlight(state)
    else:
        def fan_out(p):
            for f in tuple(sinks):  # the calibration window comes and goes
                try:
                    f(p)
                except Exception:  # a fault in one window must not stop the others from getting data
                    traceback.print_exc()
        if args.port and args.port.upper() == "BT":
            from ble_reader import BleReader  # only then: the cable works without bleak
            source = BleReader(fan_out)
            app.aboutToQuit.connect(source.stop)
        else:
            source = Reader(args.port, fan_out)
        if args.gyro:
            windows.append(gyro_live.GyroWindow(store, source))
    windows.append(Display(state, source, sinks))
    if args.style:
        windows[-1].show_style(args.style)
    if args.sim:
        windows[-1].setWindowTitle("AHRS: SIMULATION")
    if args.gps_sim:
        windows[-1].set_gps_sim(True)
    source.start()
    for w in windows:
        w.show()
    if args.shot:
        def shot():
            windows[-1].grab().save(args.shot)
            print(state.view(), source.status, getattr(getattr(source, "decoder", None), "lost", ""))
            app.quit()
        QTimer.singleShot(4000, shot)
    sys.exit(app.exec())


if __name__ == "__main__":
    main()

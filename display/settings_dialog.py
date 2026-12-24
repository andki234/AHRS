# SPDX-License-Identifier: GPL-3.0-or-later
"""The settings window of ahrs_display.py."""
from PySide6.QtCore import Qt
from PySide6.QtWidgets import QCheckBox, QComboBox, QDialog, QFormLayout, QLabel, QPushButton, QSlider, QSpinBox


class Settings(QDialog):
    """Changes apply at once and are remembered."""

    def __init__(self, display):
        super().__init__(display)
        self.d = display
        self.setWindowTitle("AHRS settings")
        self.style_box = QComboBox()
        for key, name in display.STYLES.items():
            self.style_box.addItem(name, key)
        self.style_box.setCurrentIndex(self.style_box.findData(display.gyro_style))
        self.style_box.currentIndexChanged.connect(lambda _: display.set_style(self.style_box.currentData()))
        self.free = QCheckBox("Free gyro (set by hand, not to the compass)", checked=display.gyro.free)
        self.free.toggled.connect(lambda on: on != display.gyro.free and display.gyro.toggle(*display.gyro_input()))
        self.gps = QCheckBox("Simulate GPS (starts over ESSP, tilt the sensor to fly)", checked=bool(display.state.gps))
        self.gps.setEnabled(not display.simulated)
        self.gps.toggled.connect(display.set_gps_sim)
        self.light = QSlider(Qt.Orientation.Horizontal, minimum=20, maximum=100, value=round(display.brightness * 100))
        self.light.valueChanged.connect(lambda v: display.set_brightness(v / 100))
        self.sync = QLabel()
        level, clear = QPushButton("Level: roll and pitch to 0 now"), QPushButton("Clear")
        level.clicked.connect(lambda: (display.set_level(), self.show_sync()))
        clear.clicked.connect(lambda: (display.set_level(clear=True), self.show_sync()))
        self.points = QSpinBox(minimum=0, maximum=359, value=180, wrapping=True, suffix="°")
        self.hsync = QLabel()
        here, hclear = QPushButton("Sensor points this way now"), QPushButton("Clear")
        here.clicked.connect(lambda: (display.sync_heading(self.points.value()), self.show_sync()))
        hclear.clicked.connect(lambda: (display.sync_heading(None), self.show_sync()))
        compass, both = QPushButton("Calibrate compass"), QPushButton("Calibrate accelerometer and compass")
        for button, first in ((compass, "mag"), (both, "accel")):
            button.setEnabled(not display.simulated)
            button.clicked.connect(lambda _, first=first: (self.accept(), display.calibrate(first)))
        form = QFormLayout(self)
        for name, w in (("Display style", self.style_box), ("", self.free), ("GPS", self.gps),
                        ("Brightness", self.light), ("Level", self.sync), ("", level), ("", clear),
                        ("Heading sync", self.hsync), ("Direction", self.points), ("", here), ("", hclear),
                        ("Calibration", compass), ("", both)):
            form.addRow(name, w)
        self.show_sync()

    def show_sync(self):
        roll, pitch = self.d.state.level
        self.sync.setText(self.d.message() or f"roll {roll:+.1f}°, pitch {pitch:+.1f}°")
        compass = self.d.state.compass()
        measured = "no compass" if compass is None else f"compass {compass:.0f}°"
        self.hsync.setText(f"{self.d.state.heading_sync:+.1f}° ({measured})")

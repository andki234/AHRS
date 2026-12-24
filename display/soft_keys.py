# SPDX-License-Identifier: GPL-3.0-or-later
"""The row of soft keys at the bottom of every style."""
from heading_glass import CENTER, WHITE, font
from PySide6.QtCore import QRectF, Qt
from PySide6.QtGui import QColor, QPen

KEYS_H = 34  # logical pixels


def key_at(x, y, names, width, top):
    """Name of the soft key at a logical position, or None: one row of KEYS_H, as wide as the picture."""
    if 0 <= x < width and top <= y < top + KEYS_H:
        return names[int(x * len(names) / width)] or None
    return None


def draw_keys(g, active, names, width, top):
    g.fillRect(QRectF(0, top, width, KEYS_H), QColor("#000000"))
    w = width / len(names)
    g.setFont(font(14, True))
    for i, name in enumerate(names):
        r = QRectF(i * w, top, w, KEYS_H)
        on = active.get(name, False)
        if on:
            g.fillRect(r, QColor("#c8ccd2"))
        g.setPen(QPen(QColor(255, 255, 255, 120), 1))
        g.setBrush(Qt.BrushStyle.NoBrush)
        g.drawRect(r)
        g.setPen(QColor("#000000") if on else WHITE)
        g.drawText(r, CENTER, name)

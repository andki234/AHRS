# SPDX-License-Identifier: GPL-3.0-or-later
"""Clears unused Python objects in the window's thread only."""
import gc

from PySide6.QtCore import QTimer


def collect_in_this_thread(app):
    """Python clears unused objects in whichever thread is running. In the reader's thread it can hit objects that
    the window is drawing with, and the program ends with an access violation. It takes a few milliseconds."""
    gc.disable()
    QTimer(app, timeout=gc.collect).start(10000)

# SPDX-License-Identifier: GPL-3.0-or-later
"""Decodes the packets defined in components/link/include/link.h."""
import math
import struct
import threading
import time
from collections import namedtuple

import serial
from serial.tools import list_ports

VERSION = 1
HEADER = struct.Struct("<BBHQ")
ATT, RAW, HEALTH, MAG = 1, 2, 3, 4
Att = namedtuple("Att", "t mode roll pitch yaw turn slip")
Raw = namedtuple("Raw", "t first samples")
Health = namedtuple(
    "Health",
    "t imu_ok who found0 found1 found2 found3 samples overruns i2c_errors pair_errors saturated tx_dropped "
    "rate_hz temp_c bias_x bias_y bias_z busy_permille filter_max_us",
)
Mag = namedtuple("Mag", "t ok x y z")
_ATT = struct.Struct("<B5f")
_HEALTH = struct.Struct("<BB4B6I2f3f2H")
_MAG = struct.Struct("<B3f")
_RAW = struct.Struct("<IB")
_SAMPLE = struct.Struct("<6h")
GYRO_DPS = 0.0175
ACC_G = 0.000244


def crc16(data):
    crc = 0xFFFF
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = (crc << 1 ^ 0x1021 if crc & 0x8000 else crc << 1) & 0xFFFF
    return crc


def cobs_decode(block):
    out, i = bytearray(), 0
    while i < len(block):
        code = block[i]
        if code == 0 or i + code > len(block):
            raise ValueError("bad COBS")
        out += block[i + 1 : i + code]
        i += code
        if i < len(block) and code < 255:
            out.append(0)
    return bytes(out)


class Decoder:
    """Feed bytes in any chunk size; yields decoded packets and counts damage."""

    def __init__(self):
        self.buf = bytearray()
        self.bad = self.lost = 0
        self.seq = None

    def feed(self, data):
        self.buf += data
        *blocks, rest = self.buf.split(b"\0")
        self.buf = bytearray(rest[-1024:])
        for b in blocks:
            if b:
                try:
                    yield self._packet(cobs_decode(b))
                except (ValueError, struct.error):
                    self.bad += 1

    def _packet(self, p):
        if len(p) < HEADER.size + 2 or crc16(p[:-2]) != int.from_bytes(p[-2:], "little"):
            raise ValueError("CRC")
        version, kind, seq, t_us = HEADER.unpack_from(p)
        if version != VERSION:
            raise ValueError("version")
        if self.seq is not None:
            self.lost += (seq - self.seq - 1) & 0xFFFF
        self.seq = seq
        body, t = p[HEADER.size : -2], t_us / 1e6
        if kind == ATT:
            return Att(t, *_ATT.unpack(body))
        if kind == HEALTH:
            return Health(t, *_HEALTH.unpack(body))
        if kind == MAG:
            return Mag(t, *_MAG.unpack(body))
        if kind == RAW:
            first, n = _RAW.unpack_from(body)
            if len(body) != _RAW.size + n * _SAMPLE.size:
                raise ValueError("raw length")
            return Raw(t, first, list(_SAMPLE.iter_unpack(body[_RAW.size :])))
        raise ValueError("type")


def heading(acc, mag):
    """Magnetic heading in degrees of the board's Y arrow, corrected for tilt; None if undefined.
    Only right when the board is not accelerating. Both vectors in sensor axes."""
    n = math.hypot(*acc)
    if n < 0.5:
        return None
    d = [-v / n for v in acc]
    e = [d[1] * mag[2] - d[2] * mag[1], d[2] * mag[0] - d[0] * mag[2], d[0] * mag[1] - d[1] * mag[0]]
    north_y = e[2] * d[0] - e[0] * d[2]
    if math.hypot(e[1], north_y) < 0.02:
        return None
    return math.degrees(math.atan2(e[1], north_y)) % 360


def find_port():
    for p in list_ports.comports():
        if p.vid == 0x303A:
            return p.device
    return None


class Reader(threading.Thread):
    """Reads the board in the background and reconnects when it disappears."""

    def __init__(self, port, on_packet):
        super().__init__(daemon=True)
        self.port, self.on_packet = port, on_packet
        self.decoder = Decoder()
        self.status = "connecting"
        self.running = True

    def run(self):
        while self.running:
            port = self.port or find_port()
            if not port:
                self.status = "no board found"
                time.sleep(0.5)
                continue
            try:
                with serial.Serial(port, 115200, timeout=0.05) as s:
                    self.status = port
                    self.decoder.buf.clear()
                    self.decoder.seq = None
                    settled = time.monotonic() + 0.5  # the board first sends what it had buffered
                    while self.running:
                        if settled and time.monotonic() > settled:
                            self.decoder.bad = self.decoder.lost = 0
                            settled = None
                        for p in self.decoder.feed(s.read(s.in_waiting or 1)):
                            self.on_packet(p)
            except (serial.SerialException, OSError) as e:
                self.status = f"{port}: {'busy or unavailable' if 'Permission' in str(e) else 'disconnected'}"
                time.sleep(0.5)

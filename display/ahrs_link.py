# SPDX-License-Identifier: GPL-3.0-or-later
"""Decodes the packets defined in components/link/include/link.h."""
import math
import struct
import threading
import time
from collections import deque, namedtuple

import serial
from serial.tools import list_ports

VERSION = 8
HEADER = struct.Struct("<BBHQ")
ATT, RAW, HEALTH, MAG, CALIB, GNSS, NAV, SET_CALIB = 1, 2, 3, 4, 5, 6, 7, 16
Att = namedtuple("Att", "t mode roll pitch yaw turn slip tilt_sigma heading_valid heading_sigma gyro_yaw",
                 defaults=(0.0, 0, 180.0, 0.0))  # gyro_yaw: not corrected by compass or GPS, so it never jumps
Raw = namedtuple("Raw", "t first samples")
Health = namedtuple(
    "Health",
    "t imu_ok who found0 found1 found2 found3 samples overruns i2c_errors pair_errors saturated tx_dropped "
    "rate_hz temp_c bias_x bias_y bias_z busy_permille filter_max_us gaps lost_ms restarts vibration_g",
)
Mag = namedtuple("Mag", "t ok raw_x raw_y raw_z calibrated x y z")
Calib = namedtuple("Calib", "acc_ok mag_ok acc_offset acc_scale mag_offset mag_matrix")
# Degrees, m, m/s; track and velocity are relative to true north, unlike the compass
Gnss = namedtuple("Gnss", "t ok fix_type usable satellites pps lat lon alt north east down hacc vacc sacc age")
# The wind is where the air moves to. Wind and airspeed are worked out, not measured
Nav = namedtuple("Nav", "t valid lat lon alt north east down sigma air_valid wind_north wind_east airspeed",
                 defaults=(0, 0.0, 0.0, 0.0))
_ATT = struct.Struct("<B6fB2f")
_HEALTH = struct.Struct("<BB4B6I2f3f2H3If")
_MAG = struct.Struct("<B3fB3f")
_CALIB = struct.Struct("<2B18f")
_GNSS = struct.Struct("<5B2i8f")
_NAV = struct.Struct("<B2i5fB3f")
_RAW = struct.Struct("<IB")
_SAMPLE = struct.Struct("<6h")
GYRO_DPS = 0.0175
ACC_G = 0.000488
MIN_LEVEL_GAUSS = 0.08  # less of the field across the horizon gives no direction; the filter has the same limit


def crc16(data):
    crc = 0xFFFF
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = (crc << 1 ^ 0x1021 if crc & 0x8000 else crc << 1) & 0xFFFF
    return crc


def pack_calib(c):
    return _CALIB.pack(c.acc_ok, c.mag_ok, *c.acc_offset, *c.acc_scale, *c.mag_offset, *c.mag_matrix)


def unpack_calib(body):
    v = _CALIB.unpack(body)
    return Calib(v[0], v[1], v[2:5], v[5:8], v[8:11], v[11:20])


def encode(kind, body):
    """One complete frame for the board."""
    p = HEADER.pack(VERSION, kind, 0, 0) + body
    p += crc16(p).to_bytes(2, "little")
    return b"".join(bytes([len(b) + 1]) + b for b in p.split(b"\0")) + b"\0"


def finite(values):
    """The same values, if all of them are numbers that can be shown."""
    if not all(map(math.isfinite, values)):
        raise ValueError("not finite")
    return values


def position(values, i):
    """The same values, with latitude and longitude at i and i + 1 in degrees."""
    lat, lon = values[i] / 1e7, values[i + 1] / 1e7
    if abs(lat) > 90 or abs(lon) > 180:
        raise ValueError("position out of range")
    return *values[:i], lat, lon, *values[i + 2:]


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
        self.other_version = None  # of the last packet that this program cannot read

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
            self.other_version = version
            raise ValueError("version")
        self.other_version = None
        if self.seq is not None:
            self.lost += (seq - self.seq - 1) & 0xFFFF
        self.seq = seq
        body, t = p[HEADER.size : -2], t_us / 1e6
        if kind == ATT:
            att = Att(t, *finite(_ATT.unpack(body)))
            if abs(att.roll) > 180.1 or abs(att.pitch) > 90.1 or att.tilt_sigma < 0 or att.heading_sigma < 0:
                raise ValueError("attitude out of range")
            return att
        if kind == HEALTH:
            health = Health(t, *_HEALTH.unpack(body))
            finite(health._replace(temp_c=0.0))  # the temperature is not a number until it has been read
            return health
        if kind == CALIB:
            finite(_CALIB.unpack(body))
            return unpack_calib(body)
        if kind == MAG:
            return Mag(t, *finite(_MAG.unpack(body)))
        if kind == GNSS:
            return Gnss(t, *position(finite(_GNSS.unpack(body)), 5))
        if kind == NAV:
            return Nav(t, *position(finite(_NAV.unpack(body)), 1))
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
    if math.hypot(e[1], north_y) < MIN_LEVEL_GAUSS:
        return None
    return math.degrees(math.atan2(e[1], north_y)) % 360


def find_port():
    for p in list_ports.comports():
        if p.vid == 0x303A:
            return p.device
    return None


class Reader(threading.Thread):
    """Reads the board in the background and reconnects when it disappears."""

    can_send = True

    def __init__(self, port, on_packet):
        super().__init__(daemon=True)
        self.port, self.on_packet = port, on_packet
        self.decoder = Decoder()
        self.status = "connecting"
        self.running = True
        self.outbox = deque()  # frames to send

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
                    self.outbox.clear()  # what was asked for before the board was gone must not reach it now
                    settled = time.monotonic() + 0.5  # the board first sends what it had buffered
                    while self.running:
                        if settled and time.monotonic() > settled:
                            self.decoder.bad = self.decoder.lost = 0
                            settled = None
                        while self.outbox:
                            s.write(self.outbox.popleft())
                        packets = list(self.decoder.feed(s.read(s.in_waiting or 1)))
                        other = self.decoder.other_version
                        self.status = port if other is None else f"Board sends version {other}, not {VERSION}"
                        for p in packets if settled is None else ():
                            self.on_packet(p)
            except (serial.SerialException, OSError) as e:
                self.status = f"{port}: {'busy or unavailable' if 'Permission' in str(e) else 'disconnected'}"
                time.sleep(0.5)

# SPDX-License-Identifier: GPL-3.0-or-later
"""The board over Bluetooth LE instead of the cable: ahrs_display.py BT
components/ble_link sends the same packets there. It only sends, so a calibration needs the cable."""
import asyncio
import threading
import time

from ahrs_link import VERSION, Decoder
from bleak import BleakClient, BleakScanner
from bleak.exc import BleakBluetoothNotAvailableError, BleakError

SERVICE = "7b1f0001-5a3e-4c52-9d0c-6f2e8a41c7d6"
STREAM = "7b1f0002-5a3e-4c52-9d0c-6f2e8a41c7d6"
SEARCH_S = 5.0
STOP_S = 4.0
SILENT_S = 3.0  # the board sends all the time, so then the connection is dead


class BleReader(threading.Thread):
    """Takes the place of ahrs_link.Reader. Searches again when the board disappears."""

    can_send = False

    def __init__(self, on_packet):
        super().__init__(daemon=True)
        self.on_packet = on_packet
        self.decoder = Decoder()
        self.status = "looking for the board over Bluetooth"
        self.running = True
        self.last_data = 0.0

    def run(self):
        asyncio.run(self._run())

    def stop(self):
        """Disconnect. Otherwise Windows keeps the board to itself for up to half a minute after the program ends."""
        self.running = False
        self.join(STOP_S)

    async def _run(self):
        while self.running:
            try:
                await self._listen()
            except BleakBluetoothNotAvailableError:
                self.status = "switch Bluetooth on"
            except (BleakError, OSError, TimeoutError) as e:
                self.status = f"Bluetooth: {e or type(e).__name__}"
            await asyncio.sleep(0.5)

    async def _listen(self):
        """Returns when the board is gone or was not found."""
        device = await BleakScanner.find_device_by_filter(lambda _, seen: SERVICE in seen.service_uuids, SEARCH_S)
        if device is None:
            self.status = "no board found over Bluetooth"
            return
        self.status = "connecting over Bluetooth"
        async with BleakClient(device) as client:
            self.decoder = Decoder()  # a new stream: what the old one lost is not lost now
            self.last_data = time.monotonic()
            await client.start_notify(STREAM, self.data)
            while self.running and client.is_connected and time.monotonic() - self.last_data < SILENT_S:
                await asyncio.sleep(0.1)
        self.status = "Bluetooth: disconnected"

    def data(self, _, block):
        self.last_data = time.monotonic()
        for p in self.decoder.feed(bytes(block)):
            self.on_packet(p)
        other = self.decoder.other_version
        self.status = "Bluetooth" if other is None else f"Board sends version {other}, not {VERSION}"

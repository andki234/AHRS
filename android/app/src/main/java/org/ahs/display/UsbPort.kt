// SPDX-License-Identifier: GPL-3.0-or-later
package org.ahs.display

import android.app.PendingIntent
import android.content.Context
import android.content.Intent
import android.hardware.usb.UsbConstants
import android.hardware.usb.UsbDevice
import android.hardware.usb.UsbDeviceConnection
import android.hardware.usb.UsbEndpoint
import android.hardware.usb.UsbInterface
import android.hardware.usb.UsbManager
import android.hardware.usb.UsbRequest
import org.ahs.display.core.Decoder
import org.ahs.display.core.Packet
import java.nio.ByteBuffer
import java.util.concurrent.TimeoutException

/**
 * The board on a cable: the USB port built into the ESP32-S3. All functions belong to the thread of BoardSource.
 *
 * It only listens. The control lines of the port are left alone on purpose: they can restart the board.
 */
class UsbPort(context: Context, private val onPacket: (Packet) -> Unit) : Port {
    private val app = context.applicationContext
    private val manager = app.getSystemService(UsbManager::class.java)
    override val decoder = Decoder()
    private var waiting = 0 // turns with a board that we may not open

    @Volatile override var status = ""
        private set

    /** Null without a board on the cable. */
    fun find(): UsbDevice? {
        val device = manager.deviceList.values.firstOrNull { it.vendorId == VENDOR && it.productId == PRODUCT }
        if (device == null) waiting = 0
        return device
    }

    /** Returns when the board is gone or [running] says so; soon if the board may not be opened. */
    fun use(device: UsbDevice, running: () -> Boolean) {
        if (manager.hasPermission(device)) {
            waiting = 0
            read(device, running)
        } else {
            status = "Allow USB access to the sensor"
            // Android itself asks when the board is plugged in; ask only if it did not
            if (++waiting == ASK_AFTER) ask(device)
        }
    }

    private fun ask(device: UsbDevice) {
        val answer = Intent("org.ahs.display.USB").setPackage(app.packageName) // nobody listens: use() looks itself
        manager.requestPermission(device, PendingIntent.getBroadcast(app, 0, answer, PendingIntent.FLAG_MUTABLE))
    }

    private fun read(device: UsbDevice, running: () -> Boolean) {
        val data = (0 until device.interfaceCount).map(device::getInterface)
            .firstOrNull { it.interfaceClass == UsbConstants.USB_CLASS_CDC_DATA }
        val input = data?.let { d ->
            (0 until d.endpointCount).map(d::getEndpoint).firstOrNull { it.direction == UsbConstants.USB_DIR_IN }
        }
        val connection = if (input == null) null else open(device)
        if (data == null || input == null || connection == null) {
            status = "Cannot open the sensor"
            return
        }
        try {
            if (connection.claimInterface(data, true)) {
                listen(connection, data, input, running)
            } else {
                status = "Sensor is used by another app"
            }
        } finally {
            connection.close()
        }
    }

    /** Null if the board was unplugged at this moment. */
    private fun open(device: UsbDevice): UsbDeviceConnection? = try {
        manager.openDevice(device)
    } catch (_: SecurityException) {
        null
    } catch (_: IllegalArgumentException) {
        null
    }

    private fun listen(
        connection: UsbDeviceConnection, data: UsbInterface, input: UsbEndpoint, running: () -> Boolean,
    ) {
        // One packet for each request, several in the queue: nothing waits for a buffer to fill
        val requests = List(REQUESTS) { UsbRequest() }
        try {
            for (r in requests) {
                val buffer = ByteBuffer.allocateDirect(input.maxPacketSize)
                r.clientData = buffer
                if (!r.initialize(connection, input) || !r.queue(buffer)) return
            }
            status = "Waiting for data"
            decoder.restart()
            val settled = seconds() + SETTLE_S // the board first sends what it had buffered
            var settling = true
            val bytes = ByteArray(input.maxPacketSize)
            while (running()) {
                val done = try {
                    connection.requestWait(WAIT_MS) ?: return
                } catch (_: TimeoutException) {
                    continue
                }
                val buffer = done.clientData as ByteBuffer
                buffer.flip()
                val count = buffer.remaining()
                buffer.get(bytes, 0, count)
                buffer.clear()
                if (!done.queue(buffer)) return
                if (settling && seconds() > settled) {
                    settling = false
                    decoder.clearCounts()
                }
                decoder.feed(bytes, count) { if (!settling) onPacket(it) }
            }
        } finally {
            requests.forEach(UsbRequest::close)
            connection.releaseInterface(data)
        }
    }

    private companion object {
        const val VENDOR = 0x303A
        const val PRODUCT = 0x1001
        const val REQUESTS = 8
        const val ASK_AFTER = 10
        const val WAIT_MS = 200L
        const val SETTLE_S = 0.5
    }
}

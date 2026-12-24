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
import org.ahs.display.core.LINK_VERSION
import org.ahs.display.core.State
import java.nio.ByteBuffer
import java.util.concurrent.TimeoutException
import kotlin.concurrent.thread

/**
 * Reads the board through the USB port built into the ESP32-S3, and starts again when it has been away.
 *
 * It only listens. The control lines of the port are left alone on purpose: they can restart the board.
 */
class UsbSource(context: Context, private val state: State) : Source {
    private val app = context.applicationContext
    private val manager = app.getSystemService(UsbManager::class.java)
    private val decoder = Decoder()

    @Volatile private var running = true

    @Volatile private var link = NO_BOARD
    override val status: String
        get() = decoder.otherVersion?.let { "Board sends version $it, not $LINK_VERSION" } ?: link
    override val lost get() = decoder.lost + decoder.bad
    override val simulated = false

    override fun start() {
        thread(name = "usb") { run() }
    }

    override fun stop() {
        running = false
    }

    private fun run() {
        var waiting = 0 // turns with a board that we may not open
        while (running) {
            val device = manager.deviceList.values.firstOrNull { it.vendorId == VENDOR && it.productId == PRODUCT }
            if (device == null) {
                link = NO_BOARD
                waiting = 0
            } else if (manager.hasPermission(device)) {
                waiting = 0
                read(device)
            } else {
                link = "Allow USB access to the sensor"
                // Android itself asks when the board is plugged in; ask only if it did not
                if (++waiting == ASK_AFTER) ask(device)
            }
            pause()
        }
    }

    private fun pause() = Thread.sleep(RETRY_MS)

    private fun ask(device: UsbDevice) {
        val answer = Intent("org.ahs.display.USB").setPackage(app.packageName) // nobody listens: run() looks itself
        manager.requestPermission(device, PendingIntent.getBroadcast(app, 0, answer, PendingIntent.FLAG_MUTABLE))
    }

    private fun read(device: UsbDevice) {
        val data = (0 until device.interfaceCount).map(device::getInterface)
            .firstOrNull { it.interfaceClass == UsbConstants.USB_CLASS_CDC_DATA }
        val input = data?.let { d ->
            (0 until d.endpointCount).map(d::getEndpoint).firstOrNull { it.direction == UsbConstants.USB_DIR_IN }
        }
        val connection = if (input == null) null else open(device)
        if (data == null || input == null || connection == null) {
            link = "Cannot open the sensor"
            return
        }
        try {
            if (connection.claimInterface(data, true)) {
                listen(connection, data, input)
            } else {
                link = "Sensor is used by another app"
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

    /** Returns when the board is gone or the display stops. */
    private fun listen(connection: UsbDeviceConnection, data: UsbInterface, input: UsbEndpoint) {
        // One packet for each request, several in the queue: nothing waits for a buffer to fill
        val requests = List(REQUESTS) { UsbRequest() }
        try {
            for (r in requests) {
                val buffer = ByteBuffer.allocateDirect(input.maxPacketSize)
                r.clientData = buffer
                if (!r.initialize(connection, input) || !r.queue(buffer)) return
            }
            link = "Waiting for data"
            val settled = seconds() + SETTLE_S // the board first sends what it had buffered
            var settling = true
            val bytes = ByteArray(input.maxPacketSize)
            while (running) {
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
                decoder.feed(bytes, count) { if (!settling && running) state.packet(it, seconds()) }
            }
        } finally {
            requests.forEach(UsbRequest::close)
            connection.releaseInterface(data)
        }
    }

    private companion object {
        const val NO_BOARD = "Connect the sensor"
        const val VENDOR = 0x303A
        const val PRODUCT = 0x1001
        const val REQUESTS = 8
        const val RETRY_MS = 300L
        const val ASK_AFTER = 10
        const val WAIT_MS = 200L
        const val SETTLE_S = 0.5
    }
}

// SPDX-License-Identifier: GPL-3.0-or-later
package org.ahs.display

import android.content.Context
import org.ahs.display.core.Decoder
import org.ahs.display.core.LINK_VERSION
import org.ahs.display.core.Packet
import org.ahs.display.core.State
import kotlin.concurrent.thread

/** One way to the board. */
interface Port {
    val status: String
    val decoder: Decoder
}

/** The sensor board: on a cable if there is one, otherwise over Bluetooth. Starts again when it has been away. */
class BoardSource(context: Context, private val state: State) : Source {
    @Volatile private var running = true
    private val usb = UsbPort(context, ::packet)
    private val ble = BlePort(context, ::packet)

    @Volatile private var port: Port = ble

    override val status: String
        get() = port.decoder.otherVersion?.let { "Board sends version $it, not $LINK_VERSION" } ?: port.status
    override val lost get() = port.decoder.lost + port.decoder.bad
    override val simulated = false

    override fun start() {
        thread(name = "board") {
            while (running) {
                val device = usb.find()
                if (device != null) {
                    ble.close()
                    port = usb
                    usb.use(device) { running }
                } else {
                    port = ble
                    ble.keepOpen()
                }
                Thread.sleep(RETRY_MS)
            }
            ble.close()
        }
    }

    override fun stop() {
        running = false
    }

    private fun packet(p: Packet) {
        if (running) state.packet(p, seconds())
    }

    private companion object {
        const val RETRY_MS = 300L
    }
}

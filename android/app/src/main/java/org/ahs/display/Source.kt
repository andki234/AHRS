// SPDX-License-Identifier: GPL-3.0-or-later
package org.ahs.display

import org.ahs.display.core.Att
import org.ahs.display.core.Gnss
import org.ahs.display.core.Mag
import org.ahs.display.core.Air
import org.ahs.display.core.Nav
import org.ahs.display.core.State
import kotlin.concurrent.thread
import kotlin.math.cos
import kotlin.math.sin

fun seconds() = System.nanoTime() / 1e9

/** Where the data comes from. One object for each start: stop() is final. */
interface Source {
    /** What it is doing, for the pilot. */
    val status: String

    /** Packets lost or damaged so far. */
    val lost: Int
    val simulated: Boolean
    fun start()
    fun stop()
}

/** Made-up flight for looking at the display without hardware. */
class DemoFlight(private val state: State) : Source {
    override val status = "simulation"
    override val lost = 0
    override val simulated = true

    @Volatile private var running = true

    override fun start() {
        thread(name = "demo") {
            val begin = seconds()
            var yaw = 180.0
            while (running) {
                val t = seconds() - begin
                val roll = 25 * sin(t / 4)
                yaw = (yaw + roll / 7 * STEP_S).mod(360.0)
                state.packet(
                    Att(t, 1, roll, 6 * sin(t / 5), yaw, roll / 7, 0.05 * sin(t / 2), 1.0, true, 2.0, yaw), seconds(),
                )
                val v = 28.0 // m/s
                val nose = Math.toRadians(yaw)
                val air = Air(windNorth = 0.0, windEast = 6.0, airspeed = v)
                state.packet(
                    Nav(t, true, 58.5863 + t * 1e-5, 16.2505, 900 + 5 * t, v * cos(nose), v * sin(nose) + air.windEast, 3.0, air),
                    seconds(),
                )
                state.packet(Gnss(t, true, 18), seconds())
                state.packet(Mag(ok = true, calibrated = true, field(roll, 6 * sin(t / 5), yaw)), seconds())
                Thread.sleep((STEP_S * 1000).toLong())
            }
        }
    }

    override fun stop() {
        running = false
    }

    /** A level field towards north, in sensor axes: X right, Y forward, Z up. */
    private fun field(roll: Double, pitch: Double, yaw: Double): DoubleArray {
        val (r, p, y) = listOf(roll, pitch, yaw).map(Math::toRadians)
        val forward = cos(p) * cos(y)
        val right = sin(r) * sin(p) * cos(y) - cos(r) * sin(y)
        val down = cos(r) * sin(p) * cos(y) + sin(r) * sin(y)
        return doubleArrayOf(right, forward, -down)
    }

    private companion object {
        const val STEP_S = 0.02
    }
}

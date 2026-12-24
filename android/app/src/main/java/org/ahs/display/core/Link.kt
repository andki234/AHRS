// SPDX-License-Identifier: GPL-3.0-or-later
package org.ahs.display.core

import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.abs

/** The packets of components/link/include/link.h, in the form of display/ahrs_link.py. */
const val LINK_VERSION = 8
private const val HEADER_SIZE = 12
private const val MAX_FRAME = 1024

sealed interface Packet

/** Angles in degrees. gyroYaw is not corrected by compass or GPS, so it never jumps. */
data class Att(
    val t: Double, val mode: Int, val roll: Double, val pitch: Double, val yaw: Double, val turn: Double,
    val slip: Double, val tiltSigma: Double, val headingValid: Boolean, val headingSigma: Double,
    val gyroYaw: Double,
) : Packet

/** Gyro counts, three for each sample: sensor axes X, Y, Z. */
class Raw(val gyro: ShortArray) : Packet

/** Only what the display uses. The counts are unsigned and only grow. */
data class Health(
    val t: Double, val overruns: Long, val i2cErrors: Long, val pairErrors: Long, val saturated: Long,
    val gaps: Long, val restarts: Long, val vibrationG: Double,
) : Packet

data class Mag(val ok: Boolean, val calibrated: Boolean, val field: DoubleArray) : Packet

/** Position and velocity of the aircraft, from GPS and the filter together. Degrees, metres, metres per second. */
data class Nav(
    val t: Double, val valid: Boolean, val lat: Double, val lon: Double, val alt: Double, val north: Double,
    val east: Double, val sigma: Double, val air: Air? = null,
) : Packet

/** Worked out from GPS and heading, not measured. The wind is where the air moves to; the airspeed is true. */
data class Air(val windNorth: Double, val windEast: Double, val airspeed: Double)

/** The GPS receiver. ok: it answers. */
data class Gnss(val t: Double, val ok: Boolean, val satellites: Int) : Packet

class BadPacket(text: String) : Exception(text)

fun crc16(data: ByteArray, length: Int): Int {
    var crc = 0xFFFF
    for (i in 0 until length) {
        crc = crc xor ((data[i].toInt() and 0xFF) shl 8)
        repeat(8) { crc = (if (crc and 0x8000 != 0) (crc shl 1) xor 0x1021 else crc shl 1) and 0xFFFF }
    }
    return crc
}

/** Feed bytes in any chunk size. Counts damaged and lost packets. Used by one thread; others read the counts. */
class Decoder {
    @Volatile var bad = 0
        private set

    @Volatile var lost = 0
        private set

    /** Of the last packet that this program cannot read, else null. */
    @Volatile var otherVersion: Int? = null
        private set

    private val frame = ByteArray(MAX_FRAME)
    private var length = 0
    private var tooLong = false
    private var seq: Int? = null

    /** The data comes from a new connection. */
    fun restart() {
        length = 0
        tooLong = false
        seq = null
        clearCounts()
    }

    fun clearCounts() {
        bad = 0
        lost = 0
    }

    fun feed(data: ByteArray, count: Int, onPacket: (Packet) -> Unit) {
        for (i in 0 until count) {
            if (data[i] != 0.toByte()) {
                if (length < MAX_FRAME) frame[length++] = data[i] else tooLong = true
                continue
            }
            if (length > 0) {
                try {
                    if (tooLong) throw BadPacket("length")
                    decode(cobs())?.let(onPacket)
                } catch (_: BadPacket) {
                    bad++
                }
            }
            length = 0
            tooLong = false
        }
    }

    private fun cobs(): ByteArray {
        val out = ByteArray(length)
        var n = 0
        var i = 0
        while (i < length) {
            val code = frame[i].toInt() and 0xFF
            if (i + code > length) throw BadPacket("COBS")
            for (k in i + 1 until i + code) out[n++] = frame[k]
            i += code
            if (i < length && code < 255) out[n++] = 0
        }
        return out.copyOf(n)
    }

    /** Null for a packet that the display has no use for. */
    private fun decode(p: ByteArray): Packet? {
        val end = p.size - 2
        if (end < HEADER_SIZE) throw BadPacket("length")
        val b = ByteBuffer.wrap(p).order(ByteOrder.LITTLE_ENDIAN)
        if (crc16(p, end) != b.getShort(end).toInt() and 0xFFFF) throw BadPacket("CRC")
        val version = b.get().toInt() and 0xFF
        if (version != LINK_VERSION) {
            otherVersion = version
            throw BadPacket("version")
        }
        otherVersion = null
        val kind = b.get().toInt()
        val number = b.getShort().toInt() and 0xFFFF
        seq?.let { lost += (number - it - 1) and 0xFFFF }
        seq = number
        val t = b.getLong() / 1e6
        b.limit(end)
        return when (kind) {
            1 -> attitude(b, t)
            2 -> raw(b)
            3 -> health(b, t)
            4 -> mag(b)
            5 -> null // calibration
            6 -> gnss(b, t)
            7 -> nav(b, t)
            else -> throw BadPacket("type")
        }
    }

    private fun need(b: ByteBuffer, size: Int) {
        if (b.remaining() != size) throw BadPacket("length")
    }

    private fun number(b: ByteBuffer): Double {
        val v = b.getFloat()
        if (!v.isFinite()) throw BadPacket("not finite")
        return v.toDouble()
    }

    private fun count(b: ByteBuffer) = b.getInt().toLong() and 0xFFFFFFFFL

    private fun attitude(b: ByteBuffer, t: Double): Att {
        need(b, 34)
        val a = Att(
            t, b.get().toInt() and 0xFF, number(b), number(b), number(b), number(b), number(b), number(b),
            b.get() != 0.toByte(), number(b), number(b),
        )
        if (abs(a.roll) > 180.1 || abs(a.pitch) > 90.1 || a.tiltSigma < 0 || a.headingSigma < 0) {
            throw BadPacket("attitude out of range")
        }
        return a
    }

    private fun raw(b: ByteBuffer): Raw {
        if (b.remaining() < 5) throw BadPacket("length")
        b.getInt() // number of the first sample
        val n = b.get().toInt() and 0xFF
        need(b, n * 12)
        val gyro = ShortArray(3 * n)
        for (i in 0 until n) {
            for (k in 0..2) gyro[3 * i + k] = b.getShort()
            b.position(b.position() + 6) // accelerometer
        }
        return Raw(gyro)
    }

    /** struct "<BB4B6I2f3f2H3If" in ahrs_link.py */
    private fun health(b: ByteBuffer, t: Double): Health {
        need(b, 70)
        b.position(b.position() + 6)
        count(b) // samples
        val overruns = count(b)
        val i2c = count(b)
        val pair = count(b)
        val saturated = count(b)
        count(b) // dropped by the board because nobody read them
        number(b) // rate
        b.getFloat() // the temperature is not a number until it has been read
        repeat(3) { number(b) }
        b.getInt() // load and time of the filter
        val gaps = count(b)
        count(b) // lost milliseconds
        return Health(t, overruns, i2c, pair, saturated, gaps, count(b), number(b))
    }

    /** Degrees, from an integer in units of 1e-7. */
    private fun angle(b: ByteBuffer, limit: Int): Double {
        val v = b.getInt() / 1e7
        if (abs(v) > limit) throw BadPacket("position out of range")
        return v
    }

    /** struct "<5B2i8f" in ahrs_link.py */
    private fun gnss(b: ByteBuffer, t: Double): Gnss {
        need(b, 45)
        val ok = b.get() != 0.toByte()
        b.getShort() // kind of fix, and whether the filter uses it
        val satellites = b.get().toInt() and 0xFF
        b.get() // time pulse
        angle(b, 90)
        angle(b, 180)
        repeat(8) { number(b) }
        return Gnss(t, ok, satellites)
    }

    /** struct "<B2i5fB3f" in ahrs_link.py */
    private fun nav(b: ByteBuffer, t: Double): Nav {
        need(b, 42)
        val valid = b.get() != 0.toByte()
        val lat = angle(b, 90)
        val lon = angle(b, 180)
        val alt = number(b)
        val north = number(b)
        val east = number(b)
        number(b) // down
        val sigma = number(b)
        val airValid = b.get() != 0.toByte()
        val air = Air(number(b), number(b), number(b))
        return Nav(t, valid, lat, lon, alt, north, east, sigma, air.takeIf { airValid })
    }

    private fun mag(b: ByteBuffer): Mag {
        need(b, 26)
        val ok = b.get() != 0.toByte()
        repeat(3) { number(b) }
        return Mag(ok, b.get() != 0.toByte(), doubleArrayOf(number(b), number(b), number(b)))
    }
}

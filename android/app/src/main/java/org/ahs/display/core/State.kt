// SPDX-License-Identifier: GPL-3.0-or-later
package org.ahs.display.core

import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.asin
import kotlin.math.atan2
import kotlin.math.cos
import kotlin.math.hypot
import kotlin.math.max
import kotlin.math.min
import kotlin.math.sin
import kotlin.math.sqrt

enum class Status(val text: String) { OK(""), ALIGN("ALIGN"), FAIL("ATT FAIL"), NO_DATA("NO DATA") }

/** Attitude and heading are null when they must not be shown. */
data class View(val status: Status, val att: Att?, val heading: Double?)

/** Roll and pitch in degrees. */
data class Level(val roll: Double, val pitch: Double)

private fun rad(deg: Double) = deg / 180.0 * PI
private fun deg(rad: Double) = rad / PI * 180.0

/** Attitude of the aircraft when the sensor shows [level] with the aircraft level. */
fun levelAttitude(att: Att, level: Level): Att {
    if (level == Level(0.0, 0.0)) return att
    val r = rad(att.roll)
    val p = rad(att.pitch)
    val r0 = rad(level.roll)
    val p0 = rad(level.pitch)
    val dx = -sin(p) // down, seen from the sensor
    val dy = cos(p) * sin(r)
    val dz = cos(p) * cos(r)
    val across = sin(r0) * dy + cos(r0) * dz
    val x = cos(p0) * dx + sin(p0) * across
    val y = cos(r0) * dy - sin(r0) * dz
    val z = -sin(p0) * dx + cos(p0) * across
    return att.copy(
        roll = deg(atan2(y, z)), pitch = deg(-asin(x.coerceIn(-1.0, 1.0))), slip = att.slip - sin(r0) * cos(p0),
    )
}

/** Magnetic heading of the sensor's Y arrow, corrected for tilt; null if undefined. [up] and [mag] in sensor axes. */
fun magneticHeading(up: DoubleArray, mag: DoubleArray): Double? {
    val n = sqrt(up.sumOf { it * it })
    if (n < 0.5) return null
    val d = DoubleArray(3) { -up[it] / n }
    val ex = d[1] * mag[2] - d[2] * mag[1]
    val ey = d[2] * mag[0] - d[0] * mag[2]
    val ez = d[0] * mag[1] - d[1] * mag[0]
    val northY = ez * d[0] - ex * d[2]
    return if (hypot(ey, northY) < 0.02) null else deg(atan2(ey, northY)).mod(360.0)
}

/**
 * What the display knows: latest values, heading and alarms. The same rules as display/state.py, where they are
 * explained; android/test/run.py compares the two. Times are in seconds. Any thread may call any function.
 */
class State {
    private class Tilt(val t: Double, val roll: Double, val pitch: Double)

    private var att: Att? = null
    private var shown: Att? = null
    private var health: Health? = null
    private var attTime = LONG_AGO
    private var magTime = LONG_AGO
    private var offset: Double? = null // magnetic heading minus gyro yaw
    private var clock: Double? = null // phone time minus board time of the fastest packet
    private val check = CompassCheck()
    private val recent = ArrayDeque<Tilt>() // the last second
    private var validSince: Double? = null
    private var headingKnown = false // the filter has trusted its heading since the last start
    private val faults = LinkedHashMap<String, Double>() // text: when it last happened
    private var linkLost = 0
    private val fast = IntArray(3) // samples in a row above MAX_RATE, for each axis

    /** Changes whenever gyro yaw starts again. */
    @get:Synchronized
    var epoch = 0
        private set

    @get:Synchronized
    var magCalibrated = false
        private set

    /** What the sensor shows when the aircraft is level. */
    @get:Synchronized
    var level = Level(0.0, 0.0)
        private set

    /** Set by the user: true direction minus compass, degrees. */
    @get:Synchronized
    @set:Synchronized
    var headingSync = 0.0

    @Synchronized
    fun packet(p: Packet, now: Double) {
        when (p) {
            is Att -> attitude(p, now)
            is Raw -> rates(p.gyro, now)
            is Health -> health(p, now)
            is Mag -> mag(p, now)
        }
    }

    /** Seconds that this packet took longer than the fastest one: old data must not pass as new. */
    private fun late(t: Double, now: Double): Double {
        val delay = now - t
        val last = att
        val before = clock
        val fastest = if (last == null || before == null || t < last.t) {
            delay
        } else {
            min(delay, before + LATE_CREEP * max(0.0, now - attTime))
        }
        clock = fastest
        return delay - fastest
    }

    private fun attitude(p: Att, now: Double) {
        val sent = now - late(p.t, now)
        val valid = p.mode in VALID
        validSince = if (valid) validSince ?: now else null
        val step = att?.let { p.t - it.t }
        if (!valid || (step != null && !(step >= 0 && step < GAP_S))) {
            offset = null
            check.restart()
            headingKnown = false
            epoch++
            recent.clear()
        }
        if (att?.mode == INS && valid && p.mode != INS) faults["GPS LOST"] = now
        att = p
        attTime = sent
        shown = levelAttitude(p, level)
        recent.addLast(Tilt(p.t, p.roll, p.pitch))
        headingKnown = headingKnown || p.headingValid
        while (p.t - recent.first().t > 1.0) recent.removeFirst()
    }

    /** After a movement that the gyro could not follow, attitude and heading are wrong. */
    private fun rates(gyro: ShortArray, now: Double) {
        for (i in gyro.indices) {
            val axis = i % 3
            val rate = abs(gyro[i].toInt()) * GYRO_DPS
            fast[axis] = if (rate > MAX_RATE) fast[axis] + 1 else 0
            if (fast[axis] >= FAST_SAMPLES) faults[AXES[axis] + " TOO FAST"] = now
            if (rate >= GYRO_RANGE) faults["SENSOR OVERLOAD"] = now
        }
    }

    /** The board counts faults; a count that rises is a new fault. */
    private fun health(new: Health, now: Double) {
        val old = health
        if (old != null && new.t > old.t) {
            if (new.gaps > old.gaps || new.overruns > old.overruns || new.i2cErrors > old.i2cErrors ||
                new.pairErrors > old.pairErrors
            ) {
                faults["SENSOR DATA LOST"] = now
            }
            if (new.restarts > old.restarts) faults["SENSOR RESTARTED"] = now
            if (new.saturated > old.saturated) faults["SENSOR OVERLOAD"] = now
        }
        health = new
    }

    private fun mag(p: Mag, now: Double) {
        val a = att ?: return
        if (!p.ok || a.mode !in VALID) return
        val r = rad(a.roll)
        val t = rad(a.pitch)
        val h = magneticHeading(doubleArrayOf(-sin(r) * cos(t), sin(t), cos(r) * cos(t)), p.field) ?: return
        // The gyro gives fast motion, the compass pulls slowly (2 s at 80 Hz)
        val diff = h - a.gyroYaw
        val new = offset?.let { it + wrap180(diff - it) / 160 } ?: diff
        offset = new
        magTime = now
        magCalibrated = p.calibrated
        check.add(now, a.roll, a.pitch, a.gyroYaw, new)
    }

    private fun headingAgrees(): Boolean {
        val a = att ?: return false
        val o = offset ?: return false
        return abs(wrap180(a.gyroYaw + o - a.yaw)) <= MAX_HEADING_ERROR
    }

    /** The filter trusts its heading, and the compass heading on the screen agrees with it. */
    @Synchronized
    fun headingProved() = att?.headingValid == true && headingAgrees() && !check.disturbed

    /** Texts to warn with, most important first. [lost]: packets lost or damaged on the way so far. */
    @Synchronized
    fun alarms(lost: Int, now: Double): List<String> {
        if (lost > linkLost) faults["LINK DATA LOST"] = now
        linkLost = lost
        val a = att
        // Before the filter has seen some turns it cannot know: that is a status text, not an alarm
        if (a != null && headingKnown && magCalibrated && offset != null && !(a.headingValid && headingAgrees())) {
            faults["HEADING UNCERTAIN"] = now
        }
        val out = faults.filterValues { now - it < ALARM_S }.keys.toMutableList()
        val since = validSince
        // Without attitude the horizon itself shows that it is gone
        if (a != null && since != null && now - attTime <= STALE_S) {
            if (now - max(magTime, since) > 2.0) {
                out += "COMPASS LOST"
            } else if (check.disturbed && magCalibrated) {
                out += "COMPASS DISTURBED"
            }
            if (a.tiltSigma > MAX_DOUBT_DEG) out += "HORIZON UNCERTAIN"
            if ((health?.vibrationG ?: 0.0) > MAX_VIBRATION_G) out += "HIGH VIBRATION"
        }
        return out.sortedBy { if (it in PRIORITY) PRIORITY.indexOf(it) else PRIORITY.size }
    }

    /** Present attitude becomes zero. Returns why not, or null when done. */
    @Synchronized
    fun setLevel(now: Double): String? {
        val a = att
        if (a == null || a.mode !in VALID || now - attTime > STALE_S) return "LEVEL: NO ATTITUDE"
        if (a.tiltSigma > MAX_DOUBT_DEG) return "LEVEL: HORIZON UNCERTAIN"
        if (recent.last().t - recent.first().t < 0.8 || abs(a.turn) > MAX_LEVEL_TURN ||
            recent.maxOf { it.roll } - recent.minOf { it.roll } > 0.5 ||
            recent.maxOf { it.pitch } - recent.minOf { it.pitch } > 0.5
        ) {
            return "LEVEL: HOLD STILL"
        }
        val new = Level(recent.sumOf { it.roll } / recent.size, recent.sumOf { it.pitch } / recent.size)
        if (abs(new.roll) > LEVEL_MAX || abs(new.pitch) > LEVEL_MAX) return "LEVEL: MORE THAN 15°"
        useLevel(new)
        return null
    }

    @Synchronized
    fun useLevel(new: Level) {
        level = new
        shown = att?.let { levelAttitude(it, new) }
    }

    /** Measured heading without the user's correction. */
    @Synchronized
    fun compass(now: Double): Double? {
        val a = att ?: return null
        val o = offset ?: return null
        val fresh = a.mode in VALID && now - attTime <= STALE_S && now - magTime < 1.0
        return if (fresh) (a.gyroYaw + o).mod(360.0) else null
    }

    @Synchronized
    fun view(now: Double): View {
        val a = att
        return when {
            a == null || now - attTime > STALE_S -> View(Status.NO_DATA, null, null)
            a.mode == ALIGN -> View(Status.ALIGN, null, null)
            a.mode !in VALID -> View(Status.FAIL, null, null)
            else -> View(Status.OK, shown, compass(now)?.let { (it + headingSync).mod(360.0) })
        }
    }

    private companion object {
        const val LONG_AGO = -1e9
        const val STALE_S = 0.2
        const val ALIGN = 0
        const val INS = 3
        val VALID = setOf(1, 3, 4) // without GPS, with GPS, GPS just lost
        const val ALARM_S = 10.0
        const val MAX_VIBRATION_G = 0.3
        const val MAX_DOUBT_DEG = 4.0
        const val MAX_HEADING_ERROR = 15.0
        const val GAP_S = 1.5
        const val MAX_LEVEL_TURN = 1.0
        const val LEVEL_MAX = 15.0
        const val GYRO_DPS = 0.0175
        const val GYRO_RANGE = 495.0
        const val MAX_RATE = 400.0
        const val FAST_SAMPLES = 4
        const val LATE_CREEP = 1e-4
        val AXES = arrayOf("PITCH", "ROLL", "YAW") // sensor axes X right, Y forward, Z up
        val PRIORITY = listOf(
            "HORIZON UNCERTAIN", "SENSOR OVERLOAD", "HIGH VIBRATION", "HEADING UNCERTAIN", "COMPASS DISTURBED",
            "COMPASS LOST",
        )
    }
}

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

/** Attitude, heading and position are null when they must not be shown. */
data class View(val status: Status, val att: Att?, val heading: Double?, val nav: Navigation? = null)

/**
 * Position and motion over the ground. track: true, not magnetic; null when standing. sigma in metres.
 * Airspeed and wind are worked out, not measured; null when the filter does not vouch for them.
 */
data class Navigation(
    val lat: Double, val lon: Double, val altFt: Double, val speedKt: Double, val track: Double?, val sigma: Double,
    val tasKt: Double? = null, val windKt: Double? = null, val windFrom: Double? = null,
) {
    /** Where the true wind comes from, and its speed. */
    fun windText(): String {
        val from = windFrom ?: return "---"
        val speed = windKt ?: return "---"
        // It is only known to a few knots: in a light wind the direction means nothing
        if (speed < LIGHT_KT) return "< ${LIGHT_KT.toInt()} KT"
        val tens = (Math.rint(from / 10).toInt() - 1).mod(36) * 10 + 10
        return "${tens.toString().padStart(3, '0')}°/${Math.rint(speed).toInt()} KT"
    }

    fun airspeedText() = tasKt?.let { "${Math.rint(it).toInt()} KT" } ?: "---"

    private companion object {
        const val LIGHT_KT = 5.0
    }
}

/** Mode of the board: the horizon is held by GPS. */
const val INS = 3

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
    val ny = sin(p0) * sin(r0) // the nose of the aircraft, seen from the sensor, together with cos(p0)
    val nz = sin(p0) * cos(r0)
    val turn = deg(atan2(cos(r) * ny - sin(r) * nz, cos(p) * cos(p0) + sin(p) * (sin(r) * ny + cos(r) * nz)))
    val across = sin(r0) * dy + cos(r0) * dz
    val x = cos(p0) * dx + sin(p0) * across
    val y = cos(r0) * dy - sin(r0) * dz
    val z = -sin(p0) * dx + cos(p0) * across
    return att.copy(
        roll = deg(atan2(y, z)), pitch = deg(-asin(x.coerceIn(-1.0, 1.0))), yaw = (att.yaw + turn).mod(360.0),
        gyroYaw = (att.gyroYaw + turn).mod(360.0), slip = att.slip - sin(r0) * cos(p0),
    )
}

/** Less of the field than this across the horizon gives no direction. In gauss; the filter has the same limit. */
private const val MIN_LEVEL_GAUSS = 0.08

/** Magnetic heading of the sensor's Y arrow, corrected for tilt; null if undefined. [up] and [mag] in sensor axes. */
fun magneticHeading(up: DoubleArray, mag: DoubleArray): Double? {
    val n = sqrt(up.sumOf { it * it })
    if (n < 0.5) return null
    val d = DoubleArray(3) { -up[it] / n }
    val ex = d[1] * mag[2] - d[2] * mag[1]
    val ey = d[2] * mag[0] - d[0] * mag[2]
    val ez = d[0] * mag[1] - d[1] * mag[0]
    val northY = ez * d[0] - ex * d[2]
    return if (hypot(ey, northY) < MIN_LEVEL_GAUSS) null else deg(atan2(ey, northY)).mod(360.0)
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
    private var nav: Nav? = null
    private var gnss: Gnss? = null
    private var attTime = LONG_AGO
    private var magTime = LONG_AGO
    private var magHeard = LONG_AGO // the compass answered, even if its field gave no heading
    private var measured = 0.0 // magnetic heading minus gyro yaw, lightly smoothed
    private var offset: Double? = null // the same for the heading shown: follows slowly, and not into a disturbance
    private var magYaw = 0.0 // gyro yaw at the last compass sample
    private var compassAge = 0.0 // s with a compass
    private var held = 0.0 // s that it has been too far off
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
            is Nav -> nav = p
            is Gnss -> gnss = p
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
        magHeard = now
        val r = rad(a.roll)
        val t = rad(a.pitch)
        val h = magneticHeading(doubleArrayOf(-sin(r) * cos(t), sin(t), cos(r) * cos(t)), p.field) ?: return
        follow(h - a.gyroYaw, (now - magTime).coerceIn(0.0, 0.5), abs(wrap180(a.gyroYaw - magYaw)))
        magYaw = a.gyroYaw
        magTime = now
        magCalibrated = p.calibrated
        check.add(now, a.roll, a.pitch, a.gyroYaw, measured)
    }

    /** [diff]: compass heading minus gyro yaw, [dt] seconds and [turned] degrees after the last one. */
    private fun follow(diff: Double, dt: Double, turned: Double) {
        val old = offset
        if (old == null) {
            measured = diff
            offset = diff
            compassAge = 0.0
            held = 0.0
            return
        }
        if (dt == 0.0) return
        measured += wrap180(diff - measured) * dt / COMPASS_S
        val aged = dt + turned / TURN_DEG // of the gyro
        compassAge += aged
        val gap = wrap180(measured - old)
        held = if (abs(gap) > DISTURBED_DEG && compassAge > FOLLOW_S) held + aged else 0.0
        val pull = if (held == 0.0 || held > HOLD_S) gap * aged / min(FOLLOW_S, compassAge) else 0.0
        offset = wrap180(old + pull)
    }

    private fun disturbed() = check.disturbed || held > COMPASS_S

    private fun headingAgrees(): Boolean {
        val a = att ?: return false
        val o = offset ?: return false
        return abs(wrap180(a.gyroYaw + o - a.yaw)) <= MAX_HEADING_ERROR
    }

    /** The filter trusts its heading, and the compass heading on the screen agrees with it. */
    @Synchronized
    fun headingProved() = att?.headingValid == true && headingAgrees() && !disturbed()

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
                out += if (now - magHeard > 2.0) "COMPASS LOST" else "COMPASS DISTURBED"
            } else if (disturbed() && magCalibrated) {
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
        return if (fresh) (levelAttitude(a, level).gyroYaw + o).mod(360.0) else null
    }

    private fun navigation(): Navigation? {
        val a = att ?: return null
        val n = nav ?: return null
        if (!n.valid || abs(a.t - n.t) >= NAV_STALE_S) return null
        val speed = hypot(n.north, n.east) / KT
        val track = if (speed >= MIN_TRACK_KT) deg(atan2(n.east, n.north)).mod(360.0) else null
        val air = n.air ?: return Navigation(n.lat, n.lon, n.alt / FT, speed, track, n.sigma)
        return Navigation(
            n.lat, n.lon, n.alt / FT, speed, track, n.sigma, air.airspeed / KT, hypot(air.windNorth, air.windEast) / KT,
            deg(atan2(-air.windEast, -air.windNorth)).mod(360.0),
        )
    }

    /** Used by the receiver, or null when it does not answer. */
    @Synchronized
    fun satellites(): Int? {
        val a = att ?: return null
        return gnss?.takeIf { it.ok && abs(a.t - it.t) < 2.5 }?.satellites
    }

    @Synchronized
    fun view(now: Double): View {
        val a = att
        return when {
            a == null || now - attTime > STALE_S -> View(Status.NO_DATA, null, null)
            a.mode == ALIGN -> View(Status.ALIGN, null, null, navigation())
            a.mode !in VALID -> View(Status.FAIL, null, null, navigation())
            else -> View(Status.OK, shown, compass(now)?.let { (it + headingSync).mod(360.0) }, navigation())
        }
    }

    private companion object {
        const val LONG_AGO = -1e9
        const val STALE_S = 0.2
        const val ALIGN = 0
        val VALID = setOf(1, 3, 4) // without GPS, with GPS, GPS just lost
        const val NAV_STALE_S = 0.5 // board time; it comes ten times a second
        const val KT = 0.514444 // m/s
        const val FT = 0.3048 // m
        const val MIN_TRACK_KT = 3.0 // slower, the direction of the velocity is mostly noise
        const val ALARM_S = 10.0
        const val MAX_VIBRATION_G = 0.3
        const val MAX_DOUBT_DEG = 4.0
        const val MAX_HEADING_ERROR = 15.0
        const val COMPASS_S = 2.0
        const val FOLLOW_S = 20.0
        const val DISTURBED_DEG = 10.0
        const val HOLD_S = 60.0
        const val TURN_DEG = 12.0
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

// SPDX-License-Identifier: GPL-3.0-or-later
package org.ahs.display.core

import java.util.Locale
import kotlin.math.abs
import kotlin.math.max

/** "001" to "360" */
fun threeDigits(deg: Double) = String.format(Locale.ROOT, "%03d", (Math.rint(deg).toInt() - 1).mod(360) + 1)

private fun signed(deg: Double) = String.format(Locale.ROOT, "%+.0f°", deg)

/** 58.58633 -> N58°35.18' */
fun angleText(value: Double, digits: Int, signs: String): String {
    val hundredths = Math.rint(abs(value) * 6000).toInt()
    return String.format(
        Locale.ROOT, "%s%0${digits}d°%05.2f'", signs[if (value < 0) 1 else 0], hundredths / 6000, hundredths % 6000 / 100.0,
    )
}

/** What the pilot can set, and the texts that say so. Used by the user interface thread only. */
class Instrument(val state: State) {
    val gyro = HeadingGyro()
    var bug = 360.0
    var brightness = 1.0
        private set
    private var note = ""
    private var noteTime = -1e9

    fun shownHeading(now: Double) = gyro.heading(state.view(now), state.epoch)

    fun say(text: String, now: Double) {
        note = text
        noteTime = now
    }

    fun syncBug(now: Double) {
        shownHeading(now)?.let { bug = Math.rint(it).mod(360.0) }
    }

    fun toggleFree(now: Double) = gyro.toggle(state.view(now), state.epoch)

    fun setToCompass(now: Double) = gyro.align(state.view(now), state.epoch)

    fun setLevel(now: Double) = say(state.setLevel(now) ?: "LEVEL SET", now)

    fun clearLevel(now: Double) {
        state.useLevel(Level(0.0, 0.0))
        say("LEVEL CLEARED", now)
    }

    /** The aircraft points in this direction now; null removes the correction. */
    fun syncHeading(direction: Double?, now: Double) {
        val compass = state.compass(now)
        if (direction != null && compass == null) {
            say("HDG SYNC: NO COMPASS", now)
            return
        }
        state.headingSync = if (direction == null || compass == null) 0.0 else wrap180(direction - compass)
        if (gyro.free) setToCompass(now)
    }

    fun setBrightness(value: Double) {
        brightness = value.coerceIn(0.2, 1.0)
    }

    /** What a key did or why it did nothing, for three seconds. */
    fun answer(now: Double) = if (now - noteTime < 3) note else ""

    /** The level that is in use. */
    fun levelText(): String {
        val (roll, pitch) = state.level
        return if (max(abs(roll), abs(pitch)) > 0.05) "LEVEL ${signed(roll)}/${signed(pitch)}" else ""
    }

    fun syncText() = if (abs(state.headingSync) > 0.05) "HDG SYNC ${signed(state.headingSync)}" else ""

    /** What the horizon has to manage without. */
    fun gpsNote(view: View) = when {
        view.att == null || view.att.mode == INS -> ""
        view.nav != null -> "GPS LOST: LAST KNOWN SPEED"
        else -> "NO GPS: ATT DEGRADED IN TURNS"
    }

    /** Where the heading comes from and what is wrong with it. */
    fun headingNote(view: View) = when {
        view.heading == null -> "NO HEADING"
        !state.magCalibrated -> "HDG NOT CALIBRATED"
        state.headingProved() -> "HDG MAG"
        else -> "HDG NOT PROVED"
    }
}

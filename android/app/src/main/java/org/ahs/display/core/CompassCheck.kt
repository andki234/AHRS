// SPDX-License-Identifier: GPL-3.0-or-later
package org.ahs.display.core

import kotlin.math.abs

fun wrap180(a: Double) = (a + 180.0).mod(360.0) - 180.0

/**
 * Does the compass turn as much as the gyro? Steel, magnets and currents nearby make it turn too much or too little.
 * The same rules as display/compass_check.py, where they are explained.
 */
class CompassCheck {
    var disturbed = false
        private set
    private class Point(val t: Double, val turned: Double, val angle: Double)
    private val points = ArrayDeque<Point>()
    private var turned = 0.0
    private var angle = 0.0
    private var yaw = 0.0
    private var start: Double? = null

    /** Gyro yaw starts again. An earlier verdict stays until a good turn. */
    fun restart() {
        points.clear()
        turned = 0.0
        start = null
    }

    /** offset: compass heading minus gyro yaw, smoothed. Seconds and degrees. */
    fun add(t: Double, roll: Double, pitch: Double, yawNow: Double, offset: Double) {
        if (abs(roll) > MAX_TILT || abs(pitch) > MAX_TILT) {
            restart()
            return
        }
        val begun = start ?: t.also {
            start = t
            yaw = yawNow
            angle = offset
        }
        turned += wrap180(yawNow - yaw)
        angle += wrap180(offset - angle)
        yaw = yawNow
        if (t - begun < SETTLE_S || (points.isNotEmpty() && t - points.last().t < STEP_S)) return
        points.addLast(Point(t, turned, angle))
        while (t - points.first().t > WINDOW_S) points.removeFirst()
        val turn = points.maxOf { it.turned } - points.minOf { it.turned }
        val swing = points.maxOf { it.angle } - points.minOf { it.angle }
        if (turn >= MIN_TURN && swing > MAX_SWING) {
            disturbed = true
        } else if (turn >= GOOD_TURN && swing < GOOD_SWING) {
            disturbed = false
        }
    }

    private companion object {
        const val WINDOW_S = 120.0
        const val STEP_S = 0.5
        const val SETTLE_S = 5.0
        const val MAX_TILT = 45.0
        const val MIN_TURN = 60.0
        const val GOOD_TURN = 180.0
        const val MAX_SWING = 12.0
        const val GOOD_SWING = 8.0
    }
}

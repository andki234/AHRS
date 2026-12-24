// SPDX-License-Identifier: GPL-3.0-or-later
package org.ahs.display.core

/**
 * SLAVED: follows the compass-corrected heading. FREE: like a vacuum gyro. It runs on the gyro alone, drifts, and is
 * set by hand. The same as HeadingGyro in display/heading_gyro.py.
 */
class HeadingGyro {
    var free = false
        private set
    private var cardOffset: Double? = null // card heading minus gyro yaw, in FREE
    private var epoch = -1

    /** What the card shows, or null when it must not be trusted. */
    fun heading(view: View, epochNow: Int): Double? {
        val yaw = view.att?.gyroYaw ?: return null
        if (!free) return view.heading
        if (epochNow != epoch) cardOffset = null // the board realigned, so yaw started again from zero
        return cardOffset?.let { (yaw + it).mod(360.0) }
    }

    /** Set the card to the compass. */
    fun align(view: View, epochNow: Int) {
        val yaw = view.att?.gyroYaw ?: return
        cardOffset = (view.heading ?: return) - yaw
        epoch = epochNow
    }

    fun turn(degrees: Double) {
        if (free) cardOffset = cardOffset?.plus(degrees)
    }

    fun toggle(view: View, epochNow: Int) {
        free = !free
        if (free) {
            cardOffset = null
            align(view, epochNow)
        }
    }
}

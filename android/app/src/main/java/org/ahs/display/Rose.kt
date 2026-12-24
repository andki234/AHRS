// SPDX-License-Identifier: GPL-3.0-or-later
package org.ahs.display

import android.graphics.Color
import org.ahs.display.core.threeDigits
import kotlin.math.abs

/** The heading gyro: the same picture as display/heading_glass.py, drawn around the origin. */
class Rose(private val b: Brush) {
    fun draw(heading: Double?, turn: Double, bug: Double) {
        b.disc(0f, 0f, R + 1, 0xEB080C12.toInt())
        b.ring(0f, 0f, R + 1, 0x2DFFFFFF, 1.5f)
        if (heading == null) {
            failed()
        } else {
            b.at(0f, 0f, -heading.toFloat()) { card() }
            b.at(0f, 0f, (bug - heading).toFloat()) { b.polygon(BUG, CYAN, dy = -R) }
            trend(turn)
        }
        b.polygon(AIRCRAFT, Color.WHITE)
        b.polygon(LUBBER, Color.WHITE)
        b.round(-39f, -R - 47, 78f, 32f, 4f, 0xFF8A93A0.toInt())
        b.round(-37.5f, -R - 45.5f, 75f, 29f, 3f, Color.BLACK)
        val text = heading?.let { threeDigits(it) + "°" } ?: "---"
        b.text(text, 0f, -R - 31, 25f, if (heading == null) AMBER else Color.WHITE, true)
    }

    private fun card() {
        for (d in 0 until 360 step 5) b.at(0f, 0f, d.toFloat()) {
            val ten = d % 10 == 0
            b.line(0f, -R + 1, 0f, -R + (if (ten) 16 else 9), Color.WHITE, if (ten) 2.4f else 1.6f)
            if (d % 90 == 0) {
                b.text(LETTERS[d / 90], 0f, -R + 32, 25f, Color.WHITE, true)
            } else if (d % 30 == 0) {
                b.text("${d / 10}", 0f, -R + 32, 20f, Color.WHITE)
            }
        }
    }

    /** Where the heading will be in six seconds. */
    private fun trend(turn: Double) {
        for (k in doubleArrayOf(-1.0, -0.5, 0.5, 1.0)) { // half standard and standard rate
            b.at(0f, 0f, (k * STANDARD_RATE * TREND_S).toFloat()) {
                b.line(0f, -R - 3, 0f, -R - (if (abs(k) == 1.0) 14 else 9), Color.WHITE, 2f)
            }
        }
        val ahead = (turn * TREND_S).coerceIn(-TREND_MAX, TREND_MAX).toFloat()
        if (abs(ahead) < 0.5) return
        b.arc(R + 6, -90f, ahead, MAGENTA, 5f)
        if (abs(turn * TREND_S) > TREND_MAX) { // faster than the scale shows
            b.at(0f, 0f, ahead) { b.polygon(if (ahead > 0) ARROW_RIGHT else ARROW_LEFT, MAGENTA, dy = -R - 6) }
        }
    }

    private fun failed() {
        b.line(-105f, -105f, 105f, 105f, RED, 5f)
        b.line(105f, -105f, -105f, 105f, RED, 5f)
        b.box(-62f, 34f, 124f, 36f, 0xFF0A0D12.toInt())
        b.text("HDG FAIL", 0f, 52f, 24f, RED, true)
    }

    companion object {
        const val R = 158f
        const val TOP = R + 48 // from the centre to the top of the digital heading
        private const val TREND_S = 6.0
        private const val TREND_MAX = 24.0
        private val LETTERS = arrayOf("N", "E", "S", "W")
        private val BUG = floatArrayOf(-13f, 0f, 13f, 0f, 13f, 11f, 7f, 11f, 0f, 3f, -7f, 11f, -13f, 11f)
        private val LUBBER = floatArrayOf(0f, -R + 1, -8f, -R - 15, 8f, -R - 15)
        private val ARROW_RIGHT = floatArrayOf(0f, -7f, 12f, 0f, 0f, 7f)
        private val ARROW_LEFT = floatArrayOf(0f, -7f, -12f, 0f, 0f, 7f)
        private val AIRCRAFT = floatArrayOf(
            0f, -23f, 3f, -17f, 3f, -6f, 22f, 5f, 22f, 9f, 3f, 4f, 3f, 15f, 9f, 20f, 9f, 23f, 0f, 20f,
            -9f, 23f, -9f, 20f, -3f, 15f, -3f, 4f, -22f, 9f, -22f, 5f, -3f, -6f, -3f, -17f,
        )
    }
}

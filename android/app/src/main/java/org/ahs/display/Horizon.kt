// SPDX-License-Identifier: GPL-3.0-or-later
package org.ahs.display

import android.graphics.Color
import android.graphics.LinearGradient
import android.graphics.Paint
import android.graphics.Shader
import org.ahs.display.core.Att
import org.ahs.display.core.Status
import org.ahs.display.core.View
import org.ahs.display.core.threeDigits
import kotlin.math.abs
import kotlin.math.floor
import kotlin.math.min

const val W = 640f
const val HORIZON_H = 480f
const val AMBER = 0xFFFFB400.toInt()
const val RED = 0xFFFF2020.toInt()
const val CYAN = 0xFF28E0FF.toInt()
const val MAGENTA = 0xFFFF3CF0.toInt()
const val STANDARD_RATE = 3.0 // deg/s
private const val YELLOW = 0xFFFFFF3C.toInt()
private const val DARK = 0xFF101010.toInt()
private const val PANEL = 0xA5141414.toInt()

/** White, 0 to 1 opaque. */
private fun white(alpha: Float) = Color.argb((255 * alpha.coerceIn(0f, 1f)).toInt(), 255, 255, 255)

/** The upper part: the same picture as display/glass_panel.py. Logical size W x HORIZON_H. */
class Horizon(private val b: Brush) {
    private val sky = LinearGradient(0f, -230f, 0f, 0f, 0xFF3763F6.toInt(), 0xFF80ECF6.toInt(), Shader.TileMode.CLAMP)
    private val ground = LinearGradient(0f, 0f, 0f, 215f, 0xFFCB8C2F.toInt(), 0xFF93402B.toInt(), Shader.TileMode.CLAMP)

    fun draw(view: View, detail: String) {
        val att = view.att
        if (att == null) {
            b.box(0f, 0f, W, HORIZON_H, DARK)
            noAttitude(view.status, detail)
        } else {
            b.at(CX, CY, -att.roll.toFloat()) { ladder(att.pitch.toFloat()) }
            rollArc(att.roll.toFloat())
            aircraft()
            slip(att)
        }
        tape(0f, 62f, "KTS", "GS", 19f, view.nav?.speedKt, 10)
        tape(577f, 63f, "FEET", "GPS ALT", 14f, view.nav?.altFt, 100)
        headingTape(view.heading)
    }

    private fun ladder(pitch: Float) {
        val y0 = pitch * PX_PER_DEG
        b.at(0f, y0) {
            b.box(-FAR, -FAR, 2 * FAR, FAR, Color.WHITE, sky)
            b.box(-FAR, 0f, 2 * FAR, FAR, Color.WHITE, ground)
        }
        for (d in -90..90 step 5) {
            val y = y0 - d * PX_PER_DEG
            if (d == 0 || abs(y) > 135) continue
            val color = white((135 - abs(y)) / 70)
            val half = if (d % 10 == 0) 103f else 51f
            b.line(-half, y, half, y, color, 3f)
            if (d % 10 == 0) for (x in floatArrayOf(-half - 26, half + 26)) b.text("${abs(d)}", x, y, 20f, color)
        }
    }

    private fun rollArc(roll: Float) {
        b.at(CX + 1, 301f, -roll) {
            b.arc(ARC_R, -150f, 120f, white(0.82f), 3f)
            for (a in -60..60 step 15) b.at(0f, 0f, a.toFloat()) {
                b.line(0f, -ARC_R, 0f, -ARC_R - 19, white(0.82f), 3f)
            }
        }
        b.polygon(POINTER, YELLOW)
    }

    private fun aircraft() {
        b.box(313f, 264f, 12f, 12f, YELLOW)
        b.polygon(LEFT_WING, YELLOW)
        b.polygon(RIGHT_WING, YELLOW)
    }

    private fun slip(att: Att) {
        val back = 0xBE32140C.toInt()
        b.round(213f, 413f, 209f, 45f, 7f, back)
        b.disc(316 + (att.slip * 330).coerceIn(-82.0, 82.0).toFloat(), 435.5f, 18.5f, 0xFFF3E8E4.toInt())
        for (x in floatArrayOf(294f, 337f)) b.line(x, 414f, x, 457f, Color.WHITE, 2f)
        // Turn rate: the outer marks are a standard-rate turn
        val px = (att.turn / STANDARD_RATE * 70).coerceIn(-104.0, 104.0).toFloat()
        b.box(213f, 463f, 209f, 9f, back)
        b.box(min(316f, 316 + px), 465f, abs(px), 5f, Color.WHITE)
        for (x in floatArrayOf(246f, 316f, 386f)) b.box(x - 1, 461f, 2f, 13f, Color.WHITE)
    }

    /** Speed and altitude come with GPS. */
    private fun tape(x: Float, w: Float, unit: String, name: String, nameSize: Float, value: Double?, step: Int) {
        val middle = x + w / 2
        b.text(unit, middle, 115f, 19f, white(0.75f))
        b.text(name, middle, 430f, nameSize, white(0.75f))
        b.box(x, TAPE_TOP, w, 2 * TAPE_HALF, PANEL)
        if (value != null) {
            val y0 = TAPE_TOP + TAPE_HALF
            val nearest = Math.rint(value / step).toInt()
            for (n in nearest - 3..nearest + 3) {
                if (n < 0 && value >= 0) continue // there is no negative speed
                val y = y0 - ((n - value / step) * TAPE_STEP).toFloat()
                if (abs(y - y0) < TAPE_HALF - 8 && abs(y - y0) > 24) b.text("${n * step}", middle, y, 17f, white(0.8f))
            }
            b.box(x, y0 - 17, w, 34f, 0xFF050A18.toInt())
            b.frame(x, y0 - 17, w, 34f, Color.WHITE, 1.5f)
            b.text("${Math.rint(value).toInt()}", middle, y0, if (abs(value) < 9999.5) 23f else 19f, Color.WHITE, true)
            return
        }
        b.text("NO", middle, 258f, 17f, AMBER, true)
        b.text("GPS", middle, 281f, 17f, AMBER, true)
    }

    private fun headingTape(heading: Double?) {
        b.box(0f, 0f, W, 45f, 0xFF1C3A86.toInt())
        b.box(0f, 44.5f, W, 1.5f, white(0.8f))
        if (heading != null) {
            val middle = (floor(heading / 2) * 2).toInt()
            for (t in middle - 46..middle + 46 step 2) {
                val x = 320 + ((t - heading) * 7.45).toFloat()
                val color = white((320 - abs(x - 320)) / 130)
                b.line(x, 0f, x, if (t % 10 == 0) 14f else 7f, color, 3f)
                if (t % 10 == 0) b.text(threeDigits(t.toDouble()), x, 30f, 20f, color)
            }
        }
        b.box(291f, 16f, 61f, 29f, 0xFF050A18.toInt())
        b.text(heading?.let(::threeDigits) ?: "---", 321.5f, 30.5f, 20f, if (heading == null) AMBER else Color.WHITE, true)
    }

    private fun noAttitude(status: Status, detail: String) {
        if (status == Status.ALIGN) {
            b.text(status.text, W / 2, 230f, 34f, AMBER, true)
            b.text(detail, W / 2, 275f, 18f, AMBER)
            return
        }
        b.line(75f, 60f, 565f, 465f, RED, 6f)
        b.line(565f, 60f, 75f, 465f, RED, 6f)
        b.box(180f, 222f, 280f, 84f, DARK)
        b.text(status.text, W / 2, 247f, 34f, RED, true)
        b.text(detail, W / 2, 285f, 15f, RED)
    }

    /** Small amber texts under the heading tape, at the left or right side. */
    fun note(text: String, row: Int, right: Boolean) =
        b.text(text, if (right) 570f else 70f, 58f + 18 * row, 15f, AMBER, true,
            if (right) Paint.Align.RIGHT else Paint.Align.LEFT)

    private companion object {
        const val CX = 319f // aircraft symbol
        const val CY = 269f
        const val PX_PER_DEG = 6.15f
        const val ARC_R = 205f
        const val FAR = 2000f
        const val TAPE_TOP = 131f
        const val TAPE_HALF = 139f
        const val TAPE_STEP = 45.0 // px between two numbers
        val POINTER = floatArrayOf(320f, 96f, 331f, 118f, 320f, 112f, 309f, 118f)
        val LEFT_WING = floatArrayOf(199f, 264f, 290f, 264f, 290f, 288f, 280f, 288f, 280f, 274f, 199f, 274f)
        val RIGHT_WING = floatArrayOf(438f, 264f, 347f, 264f, 347f, 288f, 357f, 288f, 357f, 274f, 438f, 274f)
    }
}

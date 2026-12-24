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
const val HORIZON_MIN_H = 480f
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

/** The upper part: the parts of display/glass_panel.py, on a high screen. Logical size W x [h]. */
class Horizon(private val b: Brush) {
    private val sky = LinearGradient(0f, -420f, 0f, 0f, 0xFF3763F6.toInt(), 0xFF80ECF6.toInt(), Shader.TileMode.CLAMP)
    private val ground = LinearGradient(0f, 0f, 0f, 400f, 0xFFCB8C2F.toInt(), 0xFF93402B.toInt(), Shader.TileMode.CLAMP)

    /** Logical height; the rest of the screen decides it. */
    var h = HORIZON_MIN_H
    private val cy get() = (HEADING_H + h) / 2 // aircraft symbol

    fun draw(view: View, detail: String) {
        val att = view.att
        if (att == null) {
            b.box(0f, 0f, W, h, DARK)
            noAttitude(view.status, detail)
        } else {
            b.at(CX, cy, -att.roll.toFloat()) { ladder(att.pitch.toFloat()) }
            rollArc(att.roll.toFloat())
            b.at(CX, cy) { aircraft() }
            b.at(0f, h - HORIZON_MIN_H) { slip(att) }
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
            if (d == 0 || abs(y) > LADDER) continue
            val color = white((LADDER - abs(y)) / 70)
            val half = if (d % 10 == 0) 120f else 60f
            b.line(-half, y, half, y, color, 3f)
            if (d % 10 == 0) for (x in floatArrayOf(-half - 26, half + 26)) b.text("${abs(d)}", x, y, 22f, color)
        }
    }

    private fun rollArc(roll: Float) {
        b.at(CX, cy + ARC_DOWN, -roll) {
            b.arc(ARC_R, -150f, 120f, white(0.82f), 3f)
            for (a in -60..60 step 15) b.at(0f, 0f, a.toFloat()) {
                b.line(0f, -ARC_R, 0f, -ARC_R - 19, white(0.82f), 3f)
            }
        }
        b.at(CX, cy + ARC_DOWN - ARC_R) { b.polygon(POINTER, YELLOW) }
    }

    private fun aircraft() {
        b.box(-7f, -7f, 14f, 14f, YELLOW)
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
        val half = cy - TAPE_TOP
        b.text(unit, middle, 115f, 19f, white(0.75f))
        b.text(name, middle, cy + half + 21, nameSize, white(0.75f))
        b.box(x, TAPE_TOP, w, 2 * half, PANEL)
        if (value != null) {
            val nearest = Math.rint(value / step).toInt()
            for (n in nearest - TAPE_NUMBERS..nearest + TAPE_NUMBERS) {
                if (n < 0 && value >= 0) continue // there is no negative speed
                val y = cy - ((n - value / step) * TAPE_STEP).toFloat()
                if (abs(y - cy) < half - 8 && abs(y - cy) > 24) b.text("${n * step}", middle, y, 17f, white(0.8f))
            }
            b.box(x, cy - 17, w, 34f, 0xFF050A18.toInt())
            b.frame(x, cy - 17, w, 34f, Color.WHITE, 1.5f)
            b.text("${Math.rint(value).toInt()}", middle, cy, if (abs(value) < 9999.5) 23f else 19f, Color.WHITE, true)
            return
        }
        b.text("NO", middle, cy - 11, 17f, AMBER, true)
        b.text("GPS", middle, cy + 12, 17f, AMBER, true)
    }

    private fun headingTape(heading: Double?) {
        b.box(0f, 0f, W, HEADING_H, 0xFF1C3A86.toInt())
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
            b.text(status.text, W / 2, cy - 25, 34f, AMBER, true)
            b.text(detail, W / 2, cy + 20, 18f, AMBER)
            return
        }
        b.line(75f, 60f, 565f, h - 15, RED, 6f)
        b.line(565f, 60f, 75f, h - 15, RED, 6f)
        b.box(180f, cy - 42, 280f, 84f, DARK)
        b.text(status.text, W / 2, cy - 17, 34f, RED, true)
        b.text(detail, W / 2, cy + 21, 15f, RED)
    }

    /** Small amber texts under the heading tape, at the left or right side. */
    fun note(text: String, row: Int, right: Boolean) =
        b.text(text, if (right) 570f else 70f, 58f + 18 * row, 15f, AMBER, true,
            if (right) Paint.Align.RIGHT else Paint.Align.LEFT)

    private companion object {
        const val CX = W / 2
        const val HEADING_H = 45f
        const val PX_PER_DEG = 9.2f
        const val LADDER = 175f // the pitch lines are gone at this distance
        const val ARC_R = 240f
        const val ARC_DOWN = 32f // centre of the roll scale under the aircraft symbol
        const val FAR = 2000f
        const val TAPE_TOP = 131f
        const val TAPE_STEP = 45.0 // px between two numbers
        const val TAPE_NUMBERS = 12 // up and down, more than fit
        val POINTER = floatArrayOf(0f, 0f, 13f, 26f, 0f, 19f, -13f, 26f)
        val LEFT_WING = floatArrayOf(-140f, -6f, -34f, -6f, -34f, 22f, -46f, 22f, -46f, 6f, -140f, 6f)
        val RIGHT_WING = floatArrayOf(140f, -6f, 34f, -6f, 34f, 22f, 46f, 22f, 46f, 6f, 140f, 6f)
    }
}

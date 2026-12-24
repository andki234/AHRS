// SPDX-License-Identifier: GPL-3.0-or-later
package org.ahs.display

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.LinearGradient
import android.graphics.Shader
import android.view.MotionEvent
import android.view.View
import org.ahs.display.core.Instrument
import org.ahs.display.core.Navigation
import org.ahs.display.core.Status
import org.ahs.display.core.angleText
import org.ahs.display.core.threeDigits
import org.ahs.display.core.wrap180
import kotlin.math.atan2
import kotlin.math.hypot
import kotlin.math.max
import kotlin.math.min

/**
 * Horizon, heading gyro and keys, drawn again for every frame of the screen.
 * Drag round the heading gyro: moves the heading bug, in FREE the card.
 */
@SuppressLint("ViewConstructor") // made by MainActivity only, never from a layout file
class GlassView(
    context: Context, private val instrument: Instrument, private val beep: () -> Unit, askHeading: () -> Unit,
) : View(context) {
    /** [hold]: must be held for a second, because a touch by mistake would falsify what is shown. */
    private class Key(val name: String, val hold: Boolean, val act: () -> Unit)

    /** Null while the display is not visible. */
    var source: Source? = null
        set(value) {
            field = value
            invalidate()
        }

    private val keys = listOf(
        Key("BUG SYNC", false) { instrument.syncBug(seconds()) },
        Key("FREE", false) { instrument.toggleFree(seconds()) },
        Key("SET CMPS", false) { instrument.setToCompass(seconds()) },
        Key("DIM", false) { instrument.setBrightness(instrument.brightness - 0.1) },
        Key("LEVEL", true) { instrument.setLevel(seconds()) },
        Key("LEVEL CLR", true) { instrument.clearLevel(seconds()) },
        Key("HDG SYNC", true) { askHeading() },
        Key("BRIGHT", false) { instrument.setBrightness(instrument.brightness + 0.1) },
    )
    private val brush = Brush()
    private val horizon = Horizon(brush)
    private val rose = Rose(brush)
    private val back = LinearGradient(0f, 0f, 0f, ROSE_MIN_H + KEYS_H, 0xFF26354A.toInt(), 0xFF0D131C.toInt(), Shader.TileMode.CLAMP)
    private var warned = emptySet<String>()

    // Logical size: W wide, and as high as the screen gives
    private var scale = 1f
    private var left = 0f
    private var top = 0f
    private var logicalH = 0f
    private val roseX = W / 2
    private var roseScale = 1f
    private var roseY = 0f

    private var pressed: Key? = null
    private var dragAngle: Double? = null
    private val holdDone = Runnable {
        pressed?.act?.invoke()
        pressed = null
    }

    private fun layout() {
        val cutout = rootWindowInsets?.displayCutout
        top = (cutout?.safeInsetTop ?: 0).toFloat()
        val h = height - top - (cutout?.safeInsetBottom ?: 0)
        scale = min(width / W, h / (HORIZON_MIN_H + ROSE_MIN_H + KEYS_H))
        left = (width - W * scale) / 2
        logicalH = h / scale
        horizon.h = max(HORIZON_MIN_H, HORIZON_SHARE * logicalH)
        val room = logicalH - horizon.h - KEYS_H - 2 * MARGIN
        roseScale = min(room / (Rose.TOP + Rose.R), ROSE_MAX_R / Rose.R)
        roseY = horizon.h + MARGIN + Rose.TOP * roseScale + (room - (Rose.TOP + Rose.R) * roseScale) / 2
    }

    override fun onDraw(canvas: Canvas) {
        val source = source ?: return
        layout()
        canvas.drawColor(Color.BLACK)
        canvas.save()
        canvas.translate(left, top)
        canvas.scale(scale, scale)
        canvas.clipRect(0f, 0f, W, logicalH)
        brush.canvas = canvas
        val now = seconds()
        val view = instrument.state.view(now)
        val detail = when (view.status) {
            Status.ALIGN -> "Keep the sensor still"
            Status.FAIL -> "Sensor not answering"
            else -> source.status
        }
        heading(view.att?.turn ?: 0.0, now)
        view.nav?.let(::position)
        canvas.save()
        canvas.clipRect(0f, 0f, W, horizon.h)
        horizon.draw(view, detail)
        if (source.simulated) {
            horizon.note("SIMULATION", 0, right = false)
        } else {
            horizon.note(instrument.gpsNote(view), 0, right = false)
        }
        horizon.note(instrument.levelText(), 1, right = false)
        horizon.note(instrument.headingNote(view), 0, right = true)
        horizon.note(instrument.syncText(), 1, right = true)
        canvas.restore()
        keys()
        answer(instrument.answer(now))
        val dark = ((1 - instrument.brightness) * 255).toInt()
        if (dark > 0) brush.box(0f, 0f, W, logicalH, Color.argb(dark, 0, 0, 0))
        warn(view.status, source.lost, now) // last, so that alarms are never dimmed
        canvas.restore()
        postInvalidateOnAnimation()
    }

    private fun heading(turn: Double, now: Double) {
        brush.at(0f, horizon.h) { brush.box(0f, 0f, W, logicalH - horizon.h, Color.BLACK, back) }
        brush.at(roseX, roseY, scale = roseScale) { rose.draw(instrument.shownHeading(now), turn, instrument.bug) }
        val free = instrument.gyro.free
        side(12f, "HDG BUG", threeDigits(instrument.bug) + "°", CYAN)
        side(W - 142, "SOURCE", if (free) "FREE GYRO" else "MAG", if (free) AMBER else Color.WHITE)
    }

    private fun position(nav: Navigation) {
        val y = logicalH - KEYS_H - 66
        side(12f, "TRK TRUE", nav.track?.let { threeDigits(it) + "°" } ?: "---", MAGENTA, y)
        val middle = (horizon.h + 14 + y) / 2
        if (y - middle > 60) { // a short screen has no room for them
            side(12f, "WIND EST", nav.windText(), Color.WHITE, middle)
            side(W - 142, "TAS EST", nav.airspeedText(), Color.WHITE, middle)
        }
        brush.round(W - 142, y, 130f, 56f, 5f, SIDE)
        val accuracy = "±${Math.rint(nav.sigma).toInt()} M  ${instrument.state.satellites() ?: 0} SAT"
        brush.text(accuracy, W - 77, y + 11, 12f, GREY)
        brush.text(angleText(nav.lat, 2, "NS"), W - 77, y + 28, 17f, Color.WHITE, true)
        brush.text(angleText(nav.lon, 3, "EW"), W - 77, y + 46, 17f, Color.WHITE, true)
    }

    private fun side(x: Float, title: String, text: String, color: Int, y: Float = horizon.h + 14) {
        brush.round(x, y, 130f, 56f, 5f, SIDE)
        brush.text(title, x + 65, y + 15, 14f, GREY)
        brush.text(text, x + 65, y + 38, if (text.length < 6) 24f else 19f, color, true)
    }

    private fun keys() {
        for ((i, key) in keys.withIndex()) {
            val x = i % KEYS_PER_ROW * KEY_W
            val y = logicalH - KEYS_H + i / KEYS_PER_ROW * KEY_H
            val on = key === pressed || (key.name == "FREE" && instrument.gyro.free)
            brush.box(x, y, KEY_W, KEY_H, if (on) 0xFFC8CCD2.toInt() else Color.BLACK)
            brush.frame(x, y, KEY_W, KEY_H, 0x78FFFFFF, 1f)
            brush.text(key.name, x + KEY_W / 2, y + KEY_H / 2, 20f, if (on) Color.BLACK else Color.WHITE, true)
        }
    }

    /** What a key did, or why it did nothing: large, next to the finger. */
    private fun answer(text: String) {
        if (text.isEmpty()) return
        val y = logicalH - KEYS_H - 54
        brush.round(40f, y, W - 80, 46f, 6f, AMBER)
        brush.text(text, W / 2, y + 23, 27f, Color.BLACK, true)
    }

    private fun warn(status: Status, lost: Int, now: Double) {
        val alarms = instrument.state.alarms(lost, now)
        val all = alarms.toMutableSet()
        if (status == Status.FAIL || status == Status.NO_DATA) all += status.text
        if ((all - warned).isNotEmpty()) beep()
        warned = all
        val shown = if (alarms.size > 3) alarms.take(2) + "+ ${alarms.size - 2} MORE FAULTS" else alarms
        for ((i, text) in shown.withIndex()) {
            val y = horizon.h - 165 + 30 * i // between the aircraft symbol and the slip ball
            brush.box(W / 2 - 130, y, 260f, 28f, AMBER)
            brush.text(text, W / 2, y + 14, 18f, Color.BLACK, true)
        }
    }

    private fun keyAt(x: Float, y: Float): Key? {
        val row = ((y - (logicalH - KEYS_H)) / KEY_H)
        if (row < 0 || row >= keys.size / KEYS_PER_ROW || x < 0 || x >= W) return null
        return keys[row.toInt() * KEYS_PER_ROW + (x / KEY_W).toInt()]
    }

    override fun onTouchEvent(event: MotionEvent): Boolean {
        val x = (event.x - left) / scale
        val y = (event.y - top) / scale
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN -> down(x, y)
            MotionEvent.ACTION_MOVE -> {
                if (pressed != null && keyAt(x, y) !== pressed) release()
                drag(x, y)
            }
            MotionEvent.ACTION_UP -> {
                pressed?.let { if (it.hold) instrument.say("HOLD ${it.name} FOR 1 SECOND", seconds()) else performClick() }
                release()
            }
            MotionEvent.ACTION_CANCEL -> release()
        }
        return true
    }

    /** A short touch of a key that needs no holding. */
    override fun performClick(): Boolean {
        super.performClick()
        pressed?.act?.invoke()
        return true
    }

    private fun down(x: Float, y: Float) {
        pressed = keyAt(x, y)
        if (pressed?.hold == true) postDelayed(holdDone, HOLD_MS)
        val r = hypot(x - roseX, y - roseY) / roseScale
        dragAngle = if (pressed == null && r > DRAG_MIN_R && r < Rose.R + 20) angle(x, y) else null
    }

    private fun release() {
        removeCallbacks(holdDone)
        pressed = null
        dragAngle = null
    }

    private fun angle(x: Float, y: Float) = Math.toDegrees(atan2((x - roseX).toDouble(), (roseY - y).toDouble()))

    private fun drag(x: Float, y: Float) {
        val before = dragAngle ?: return
        val turned = wrap180(angle(x, y) - before)
        dragAngle = before + turned
        if (instrument.gyro.free) {
            instrument.gyro.turn(-turned) // the card follows the finger
        } else {
            instrument.bug = (instrument.bug + turned).mod(360.0)
        }
    }

    private companion object {
        const val SIDE = 0xEB080C12.toInt()
        const val GREY = 0xFF9AA3B0.toInt()
        const val HORIZON_SHARE = 0.6f // of the screen; heading gyro and keys share the rest
        const val ROSE_MIN_H = 320f
        const val ROSE_MAX_R = 172f // the boxes at its sides stay free
        const val MARGIN = 8f
        const val KEYS_PER_ROW = 4
        const val KEY_W = W / KEYS_PER_ROW
        const val KEY_H = 64f
        const val KEYS_H = 2 * KEY_H
        const val HOLD_MS = 1000L
        const val DRAG_MIN_R = 50f
    }
}

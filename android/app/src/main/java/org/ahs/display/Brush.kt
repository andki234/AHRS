// SPDX-License-Identifier: GPL-3.0-or-later
package org.ahs.display

import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Path
import android.graphics.RectF
import android.graphics.Shader
import android.graphics.Typeface

/** Drawing in one line. Reuses its objects, so that a picture creates no garbage. */
class Brush {
    lateinit var canvas: Canvas
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG)
    private val letters = Paint(Paint.ANTI_ALIAS_FLAG)
    private val path = Path()
    private val rect = RectF()
    private val normal = Typeface.create("sans-serif", Typeface.NORMAL)
    private val bold = Typeface.create("sans-serif-medium", Typeface.NORMAL)

    private fun fill(color: Int, shader: Shader? = null) = paint.apply {
        style = Paint.Style.FILL
        this.color = color
        this.shader = shader
    }

    private fun stroke(color: Int, width: Float) = paint.apply {
        style = Paint.Style.STROKE
        strokeWidth = width
        this.color = color
        shader = null
    }

    fun line(x1: Float, y1: Float, x2: Float, y2: Float, color: Int, width: Float) =
        canvas.drawLine(x1, y1, x2, y2, stroke(color, width))

    fun box(x: Float, y: Float, w: Float, h: Float, color: Int, shader: Shader? = null) =
        canvas.drawRect(x, y, x + w, y + h, fill(color, shader))

    fun round(x: Float, y: Float, w: Float, h: Float, r: Float, color: Int) {
        rect.set(x, y, x + w, y + h)
        canvas.drawRoundRect(rect, r, r, fill(color))
    }

    fun frame(x: Float, y: Float, w: Float, h: Float, color: Int, width: Float) =
        canvas.drawRect(x, y, x + w, y + h, stroke(color, width))

    fun disc(x: Float, y: Float, r: Float, color: Int) = canvas.drawCircle(x, y, r, fill(color))

    fun ring(x: Float, y: Float, r: Float, color: Int, width: Float) = canvas.drawCircle(x, y, r, stroke(color, width))

    /** Around the origin. Degrees clockwise, 0 is to the right. */
    fun arc(r: Float, start: Float, sweep: Float, color: Int, width: Float) {
        rect.set(-r, -r, r, r)
        canvas.drawArc(rect, start, sweep, false, stroke(color, width))
    }

    /** x1, y1, x2, y2, ... */
    fun polygon(points: FloatArray, color: Int, dx: Float = 0f, dy: Float = 0f) {
        path.rewind()
        for (i in points.indices step 2) {
            if (i == 0) path.moveTo(points[0] + dx, points[1] + dy) else path.lineTo(points[i] + dx, points[i + 1] + dy)
        }
        path.close()
        canvas.drawPath(path, fill(color))
    }

    /** x: centre, left or right edge as align says. y: middle of the capital letters. */
    fun text(s: String, x: Float, y: Float, size: Float, color: Int, strong: Boolean = false,
             align: Paint.Align = Paint.Align.CENTER) {
        letters.textSize = size
        letters.color = color
        letters.typeface = if (strong) bold else normal
        letters.textAlign = align
        canvas.drawText(s, x, y + size * CAP_HEIGHT / 2, letters)
    }

    /** Calls [draw] with the axes moved, turned and enlarged. */
    inline fun at(x: Float, y: Float, angle: Float = 0f, scale: Float = 1f, draw: () -> Unit) {
        canvas.save()
        canvas.translate(x, y)
        canvas.rotate(angle)
        canvas.scale(scale, scale)
        draw()
        canvas.restore()
    }

    private companion object {
        const val CAP_HEIGHT = 0.71f
    }
}

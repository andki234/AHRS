// SPDX-License-Identifier: GPL-3.0-or-later
package org.ahs.display

import android.Manifest
import android.app.Activity
import android.app.AlertDialog
import android.content.pm.PackageManager
import android.media.AudioManager
import android.media.ToneGenerator
import android.os.Bundle
import android.view.WindowInsets
import android.view.WindowInsetsController
import android.view.WindowManager
import org.ahs.display.core.Instrument
import org.ahs.display.core.Level
import org.ahs.display.core.State

/** Shows the sensor board. Start with "--ez demo true" for a made-up flight, marked SIMULATION. */
class MainActivity : Activity() {
    private val instrument = Instrument(State())
    private lateinit var view: GlassView
    private var tone: ToneGenerator? = null

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        load()
        view = GlassView(this, instrument, ::beep, ::askHeading)
        setContentView(view)
        val wanted = arrayOf(Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT)
        if (wanted.any { checkSelfPermission(it) != PackageManager.PERMISSION_GRANTED }) {
            requestPermissions(wanted, 0) // the answer is seen by BlePort, which looks again and again
        }
    }

    override fun onStart() {
        super.onStart()
        tone = try {
            ToneGenerator(AudioManager.STREAM_ALARM, ToneGenerator.MAX_VOLUME)
        } catch (_: RuntimeException) {
            null // no sound is available; the alarms are still on the screen
        }
        val demo = intent.getBooleanExtra("demo", false)
        view.source = (if (demo) DemoFlight(instrument.state) else BoardSource(this, instrument.state)).also(Source::start)
    }

    override fun onStop() {
        view.source?.stop()
        view.source = null
        tone?.release()
        tone = null
        save()
        super.onStop()
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (hasFocus) {
            window.insetsController?.run {
                systemBarsBehavior = WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
                hide(WindowInsets.Type.systemBars())
            }
        }
    }

    private fun beep() {
        tone?.startTone(ToneGenerator.TONE_PROP_BEEP2, BEEP_MS)
    }

    /** On the ground: the aircraft is known to point in one of the main directions. */
    private fun askHeading() {
        val names = arrayOf("N 360°", "E 090°", "S 180°", "W 270°", "Clear")
        val directions = arrayOf(360.0, 90.0, 180.0, 270.0, null)
        AlertDialog.Builder(this).setTitle("The aircraft now points to")
            .setItems(names) { _, i ->
                instrument.syncHeading(directions[i], seconds())
                save()
            }.show()
    }

    private fun load() {
        val p = getPreferences(MODE_PRIVATE)
        fun value(name: String, default: Double) = p.getFloat(name, default.toFloat()).toDouble()
        instrument.state.useLevel(Level(value("level_roll", 0.0), value("level_pitch", 0.0)))
        instrument.state.headingSync = value("heading_sync", 0.0)
        instrument.bug = value("heading_bug", 360.0)
        instrument.setBrightness(value("brightness", 1.0))
    }

    private fun save() {
        val level = instrument.state.level
        getPreferences(MODE_PRIVATE).edit()
            .putFloat("level_roll", level.roll.toFloat()).putFloat("level_pitch", level.pitch.toFloat())
            .putFloat("heading_sync", instrument.state.headingSync.toFloat())
            .putFloat("heading_bug", instrument.bug.toFloat())
            .putFloat("brightness", instrument.brightness.toFloat()).apply()
    }

    private companion object {
        const val BEEP_MS = 400
    }
}

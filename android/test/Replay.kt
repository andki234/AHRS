// SPDX-License-Identifier: GPL-3.0-or-later
package org.ahs.display.core

import java.io.DataInputStream
import java.io.EOFException
import java.io.File
import java.util.Locale

/** Plays the script that run.py wrote, and prints what the display would show after each step. */
fun main(args: Array<String>) {
    val decoder = Decoder()
    val state = State()
    val instrument = Instrument(state)
    val gyro = instrument.gyro
    val out = StringBuilder()
    DataInputStream(File(args[0]).inputStream().buffered()).use { s ->
        while (true) {
            val op = try {
                s.readByte().toInt()
            } catch (_: EOFException) {
                break
            }
            val now = s.readDouble()
            val value = s.readDouble()
            val data = ByteArray(s.readInt()).also(s::readFully)
            var note = ""
            when (op) {
                0 -> decoder.feed(data, data.size) { state.packet(it, now) }
                1 -> note = state.setLevel(now) ?: ""
                2 -> instrument.clearLevel(now)
                3 -> instrument.syncHeading(value, now)
                4 -> instrument.syncHeading(null, now)
                5 -> instrument.toggleFree(now)
                6 -> instrument.setToCompass(now)
                7 -> gyro.turn(value)
            }
            val view = state.view(now)
            val a = view.att
            val n = view.nav
            val numbers = listOf(
                a?.roll, a?.pitch, a?.slip, view.heading, instrument.shownHeading(now), a?.yaw,
                n?.speedKt, n?.altFt, n?.track, n?.lat, n?.lon, n?.sigma, n?.tasKt, n?.windKt, n?.windFrom, state.satellites()?.toDouble(),
            )
                .joinToString(",") { it?.let { v -> String.format(Locale.ROOT, "%.6f", v) } ?: "-" }
            val alarms = state.alarms(decoder.lost + decoder.bad, now).joinToString("+")
            out.append(
                "${view.status}|$numbers|$alarms|${state.headingProved()}|${state.magCalibrated}|${state.epoch}|" +
                    "${decoder.bad}|${decoder.lost}|${decoder.otherVersion ?: "-"}|$note|${n?.windText() ?: "-"}|" +
                    "${n?.airspeedText() ?: "-"}\n",
            )
        }
    }
    File(args[1]).writeText(out.toString())
}

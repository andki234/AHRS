// SPDX-License-Identifier: GPL-3.0-or-later
package org.ahs.display

import android.Manifest
import android.annotation.SuppressLint
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothGatt
import android.bluetooth.BluetoothGattCallback
import android.bluetooth.BluetoothGattCharacteristic
import android.bluetooth.BluetoothGattDescriptor
import android.bluetooth.BluetoothManager
import android.bluetooth.BluetoothProfile
import android.bluetooth.BluetoothStatusCodes
import android.bluetooth.le.BluetoothLeScanner
import android.bluetooth.le.ScanCallback
import android.bluetooth.le.ScanFilter
import android.bluetooth.le.ScanResult
import android.bluetooth.le.ScanSettings
import android.content.Context
import android.content.pm.PackageManager
import android.os.ParcelUuid
import org.ahs.display.core.Decoder
import org.ahs.display.core.Packet
import java.util.UUID

/**
 * The board over Bluetooth LE: components/ble_link. BoardSource calls keepOpen() again and again; Android calls the
 * callbacks in threads of its own. A callback of an old connection is recognised and ignored.
 */
@SuppressLint("MissingPermission") // keepOpen() asks first, and nothing else starts a connection
class BlePort(context: Context, private val onPacket: (Packet) -> Unit) : Port {
    private val app = context.applicationContext
    private val adapter = app.getSystemService(BluetoothManager::class.java)?.adapter
    override val decoder = Decoder()

    @Volatile override var status = SEARCHING
        private set

    @Volatile private var lastSign = 0.0 // when the board or Android last answered
    private var scan: Scan? = null
    private var gatt: BluetoothGatt? = null
    private var nextScan = 0.0

    /** Search, connect, or give up a connection that gives nothing. Does not block. */
    @Synchronized
    fun keepOpen() {
        val allowed = PERMISSIONS.all { app.checkSelfPermission(it) == PackageManager.PERMISSION_GRANTED }
        val scanner = if (allowed) adapter?.bluetoothLeScanner else null // null while Bluetooth is off
        if (scanner == null) {
            close()
            status = when {
                adapter == null -> "Connect the cable"
                allowed -> "Switch Bluetooth on"
                else -> "Allow nearby devices, or use the cable"
            }
        } else if (gatt != null) {
            if (seconds() - lastSign > SILENT_S) close()
        } else if (scan == null && seconds() > nextScan) {
            status = SEARCHING
            val filter = ScanFilter.Builder().setServiceUuid(ParcelUuid(SERVICE)).build()
            val settings = ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build()
            scan = Scan(scanner).also { scanner.startScan(listOf(filter), settings, it) }
            nextScan = seconds() + SCAN_PAUSE_S
        }
    }

    @Synchronized
    fun close() {
        stopScan()
        gatt?.close()
        gatt = null
    }

    private fun stopScan() {
        // With Bluetooth off the search has ended by itself
        scan?.let { if (adapter?.isEnabled == true) it.scanner.stopScan(it) }
        scan = null
    }

    @Synchronized
    private fun found(by: Scan, device: BluetoothDevice) {
        if (scan !== by) return
        stopScan()
        status = "Connecting"
        lastSign = seconds()
        gatt = device.connectGatt(app, false, Connection(), BluetoothDevice.TRANSPORT_LE)
    }

    @Synchronized
    private fun scanFailed(by: Scan) {
        if (scan === by) scan = null
    }

    @Synchronized
    private fun drop(old: BluetoothGatt) {
        old.close()
        if (gatt === old) {
            gatt = null
            status = SEARCHING
        }
    }

    private inner class Scan(val scanner: BluetoothLeScanner) : ScanCallback() {
        override fun onScanResult(callbackType: Int, result: ScanResult) = found(this, result.device)

        override fun onScanFailed(errorCode: Int) = scanFailed(this)
    }

    /** One step starts the next: connected, longer packets, services, packets on. */
    private inner class Connection : BluetoothGattCallback() {
        override fun onConnectionStateChange(gatt: BluetoothGatt, result: Int, state: Int) {
            lastSign = seconds()
            if (result == BluetoothGatt.GATT_SUCCESS && state == BluetoothProfile.STATE_CONNECTED) {
                gatt.requestConnectionPriority(BluetoothGatt.CONNECTION_PRIORITY_HIGH)
                if (!gatt.requestMtu(MTU)) drop(gatt)
            } else {
                drop(gatt)
            }
        }

        override fun onMtuChanged(gatt: BluetoothGatt, mtu: Int, result: Int) {
            lastSign = seconds()
            if (!gatt.discoverServices()) drop(gatt)
        }

        override fun onServicesDiscovered(gatt: BluetoothGatt, result: Int) {
            lastSign = seconds()
            val stream = gatt.getService(SERVICE)?.getCharacteristic(STREAM)
            val switch = stream?.getDescriptor(SWITCH)
            decoder.restart()
            if (switch == null || !gatt.setCharacteristicNotification(stream, true) ||
                gatt.writeDescriptor(switch, BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE) !=
                BluetoothStatusCodes.SUCCESS
            ) {
                drop(gatt)
            } else {
                status = "Waiting for data"
            }
        }

        override fun onCharacteristicChanged(
            gatt: BluetoothGatt, characteristic: BluetoothGattCharacteristic, value: ByteArray,
        ) {
            if (gatt !== this@BlePort.gatt) return
            lastSign = seconds()
            decoder.feed(value, value.size, onPacket)
        }
    }

    private companion object {
        val PERMISSIONS = listOf(Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT)
        val SERVICE: UUID = UUID.fromString("7b1f0001-5a3e-4c52-9d0c-6f2e8a41c7d6")
        val STREAM: UUID = UUID.fromString("7b1f0002-5a3e-4c52-9d0c-6f2e8a41c7d6")
        val SWITCH: UUID = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb") // of Bluetooth itself
        const val SEARCHING = "Looking for the sensor"
        const val MTU = 247
        const val SILENT_S = 6.0
        const val SCAN_PAUSE_S = 7.0 // Android refuses more than five searches in 30 s
    }
}

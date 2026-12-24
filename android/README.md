# AHRS display for Android

Shows the horizon and the heading gyro of the sensor board on a phone, over Bluetooth or a USB cable.
**Never a primary flight reference.** Tried over Bluetooth on a Samsung S25+ (Android 17), standing
still. Not yet tried in a car or an aircraft.

## Connect

Android 13 or newer. The app looks for the board by itself. A cable goes before Bluetooth.

**Bluetooth LE.** Power the board from a power bank or 5 V USB, and allow "nearby devices" when Android asks. The board
is called AHRS. No pairing: the board only sends, so a phone cannot change anything on it, but anybody near can listen.
It serves one phone at a time. The PC display can be connected by USB at the same time.

**Cable.** The phone also powers the board.

- The phone must have USB host (OTG).
- USB-C cable with data, from the phone to the port of the ESP32-S3 that the PC uses (its built-in USB, 303A:1001).
  If the board gets no power from a C-to-C cable, use an OTG adapter and a USB-A cable.
- The app opens when the board is plugged in. Tick "always" when Android asks.

The app only listens to the board. Calibrate with the PC display; the board keeps the calibration.

## GPS

Speed over the ground (knots), GPS altitude (feet), true track, position, accuracy and satellites come from the board, not
from the phone. They disappear when they are old. `NO GPS: ATT DEGRADED IN TURNS` and `GPS LOST: LAST KNOWN SPEED` say
what the horizon has to do without.

`WIND EST` and `TAS EST` are worked out, not measured: see "Wind and airspeed" in the main README.
**Never use this airspeed to stay clear of a stall.**

## Use

The horizon has 60 % of the screen, the heading gyro and the keys the rest.

| Key | Function |
|---|---|
| BUG SYNC | Heading bug to the present heading. Drag round the rose to move it |
| FREE | Heading from the gyro alone. Drag round the rose to turn the card |
| SET CMPS | Free gyro to the compass |
| DIM, BRIGHT | Darker or lighter picture. Alarms are never dimmed |
| LEVEL (hold 1 s) | Present roll and pitch become zero. Refused in a turn, or above 15°; the screen says why |
| LEVEL CLR (hold 1 s) | Remove that correction |
| HDG SYNC (hold 1 s) | Tell the app which way the aircraft points, or clear the correction |

Level and heading corrections are kept in the phone. They are not shared with the PC display.

## Build and test

Open this folder in Android Studio, or in PowerShell from this folder:

```
$env:JAVA_HOME = "C:\Program Files\Android\Android Studio\jbr"
.\gradlew assembleDebug lintDebug
adb install -r app\build\outputs\apk\debug\app-debug.apk
```

- `android/test/run.py` compares the calculations with the Python display on made-up, partly broken data.
- Without a board: `adb shell am start -n org.ahs.display/.MainActivity --ez demo true` (marked SIMULATION).

## Files

`core/` has no Android code: packets (`Link.kt`), values and alarms (`State.kt`), compass check, free gyro, settings.
It follows `display/ahrs_link.py`, `state.py`, `compass_check.py` and `heading_gyro.py`: **change both together.**
The rest reads Bluetooth and USB (`BoardSource.kt`, `BlePort.kt`, `UsbPort.kt`) and draws (`GlassView.kt`, `Horizon.kt`, `Rose.kt`).

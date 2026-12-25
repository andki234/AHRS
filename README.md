<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# ahs: attitude, heading and navigation for an experimental aircraft

An ESP32-S3 board reads a gyro, an accelerometer and a compass, calculates the attitude with a Kalman filter, and sends
it over USB or Bluetooth to an instrument display on a PC, or to an [app on an Android phone](#use-the-android-app).

> **Never use this as a primary flight reference.** It is experimental, not certified, and has not been tested in a
> car or in flight. Known cases where it can show a wrong horizon are listed under [Known limits](#known-limits).

![The display, flying the built-in simulation](docs/images/display_full.png)

*The display with a simulated flight. The picture was taken before GPS was connected.*

## Status

| Part | State |
|---|---|
| Horizon from gyro and accelerometer | Works on the board, tested on the bench |
| Heading from gyro and compass | Works on the board, needs calibration where it is mounted |
| Display, alarms, calibration tool | Work |
| GPS (u-blox NEO-M9N) | Works on the board, standing still. Not tested in motion. `GPS SIM` in the display is invented data |
| Speed, altitude, position | In the PC display and in the app. Tested standing still only |
| Wind and airspeed, worked out | Simulated flights only. Not measured: there is no airspeed sensor |
| Android app | Works over Bluetooth on a Samsung S25+ with Android 17, standing still. The cable is not tested with a phone |
| Test in a car or an aircraft | Not done |

## Hardware

- ESP32-S3 DevKit with 32 MB octal flash
- Adafruit LSM6DSOX + LIS3MDL board (gyro, accelerometer, compass)
- SparkFun NEO-M9N GPS board (SMA) with an active GPS antenna. Optional
- Windows PC with USB
- Android phone, Android 13 or newer. Optional
- Air data board for static, total and TE pressure. Drawn, not built: see [Hardware](cad/README.md)

![How the boards are connected to the DevKit](docs/images/wiring.png)

| Sensor board | ESP32-S3 |
|---|---|
| VIN | 3V3 |
| GND | GND |
| SDA | GPIO8 |
| SCL | GPIO9 |

| GPS board | ESP32-S3 |
|---|---|
| 3V3 | 3V3 |
| GND | GND |
| TX/SDO | GPIO17 |
| RX/SDI | GPIO16 |
| PPS | GPIO15 |

Mount the sensor with the **Y arrow forward, the X arrow to the right and the parts side up**. Connect the PC to the
board's native USB port. Give the GPS antenna a free view of
the sky, and keep its magnet away from the compass.

## Get started

**1. PC programs** (PowerShell, in the project folder):

```
python -m venv .venv
.venv\Scripts\python -m pip install -r requirements.txt
```

**2. Try the display without hardware:**

```
.venv\Scripts\python display\ahrs_display.py --sim
```

**3. Build and flash the board** with ESP-IDF v6.1.1. Replace `COM12` with your port:

```
. C:\Espressif\tools\Microsoft.v6.1.1.PowerShell_profile.ps1
python "$env:IDF_PATH\tools\idf.py" -p COM12 flash
```

**4. Calibrate**, then **5. start the display.** Only one program can use the port at a time. Later you can also
start a calibration from the display's settings (right click).

Without the cable: write `BT` instead of `COM12` to start the display over Bluetooth. Power the board from a power bank
or 5 V USB. It serves one receiver at a time, so not the phone as well. Calibration needs the cable.

```
.venv\Scripts\python display\calibrate.py COM12
.venv\Scripts\python display\ahrs_display.py COM12
```

Calibrate the compass, and test the heading, at least a metre from loudspeakers, computers and steel. Calibration only
removes what turns with the sensor, not the field of a loudspeaker on the table. On our bench, with two loudspeakers
nearby, the compass was up to 17° wrong in some directions. Lifted away from the table it was right.

The board saves a calibration only when it has been still for two seconds, so that it can never happen in flight.

Keep the sensor still for some seconds after start. The display shows `ALIGN` until the horizon is ready.

**6. Check the directions before you trust anything.** Lift the front edge: the nose must go up. Lift the left side: the
display must show a right bank. Point the Y arrow in a known direction and compare the heading.

## Use the display

There are three styles. Choose one in the settings, or at start with `--style full`, `glass` or `classic`. All show the
same data and warnings, and have a row of buttons at the bottom. The first picture on this page shows `full`.

| `glass`: glass heading gyro | `classic`: classic instruments |
|---|---|
| ![Horizon above a glass cockpit heading rose](docs/images/display_glass.png) | ![Mechanical-style attitude indicator, turn-and-slip indicator and heading gyro](docs/images/display_classic.png) |

| Key | Does |
|---|---|
| `P` or LEVEL | Present roll and pitch become zero (sensor still, aircraft level). `Shift+P` clears it |
| `S` or right click | Settings: display style, brightness, level, heading sync, calibration |
| `H` | Heading bug to the present heading |
| `G`, `C` | Heading gyro free or slaved; set the free gyro to the compass |
| `M` or GPS SIM | GPS simulator on or off. Speed, altitude, position and heading are made up; the horizon stays real |
| Up, Down, `F` | Brightness, full screen |

| Warning | Means |
|---|---|
| Red cross, `NO DATA` or `FAIL` | No attitude. Do not use the horizon |
| `HORIZON UNCERTAIN` | The filter doubts its own horizon by more than 4° |
| `HIGH VIBRATION` | More than 0.3 g RMS. The horizon can go wrong. Improve the mounting |
| `SENSOR DATA LOST`, `SENSOR RESTARTED` | Samples were missed, or the sensor was restarted after a fault |
| `ROLL`, `PITCH` or `YAW TOO FAST` | More than 400°/s about that axis. The gyro can measure 500°/s |
| `SENSOR OVERLOAD` | A movement was larger than the sensor can measure. Horizon and heading can be wrong for a while: hold still or fly straight and level, and check them |
| `Board sends version …` | Firmware and display do not belong together. Flash the board again |
| `GPS LOST` | The filter has had no usable GPS for a second. The horizon gets worse in long turns |
| `COMPASS LOST` | No compass data for 2 seconds |
| `COMPASS DISTURBED` | In turns the compass and the gyro differ by more than 12°. Look for loudspeakers, steel, magnets and currents nearby. Goes out after half a turn where they agree. Also shown, with a cross over the heading, when the field points almost straight down: calibrate again, away from magnets |
| `HEADING UNCERTAIN` | The filter no longer trusts the heading, or the heading shown is more than 15° from the filter's own |
| `LINK DATA LOST` | Packets were lost on the way to the PC or the phone |

`NOT PROVED` beside the heading means that the filter has not yet seen enough turns to check the compass. It is normal
after each start. The heading may be right, but compare it with another source.

## Use the Android app

| In flight | Free gyro | Answer to a key | No data from the board |
|---|---|---|---|
| <img src="docs/images/android_app.png" width="200" alt="Large horizon in a right turn, below it the heading gyro and eight keys"> | <img src="docs/images/android_free_gyro.png" width="200" alt="The same picture with FREE GYRO in amber as the source of the heading"> | <img src="docs/images/android_key.png" width="200" alt="Amber box above the keys: HOLD LEVEL FOR 1 SECOND"> | <img src="docs/images/android_no_data.png" width="200" alt="Red cross instead of the horizon"> |

*The flight is simulated. Pictures from the Android emulator.*

The app shows the horizon, heading, GPS speed, altitude, track and position, with the same warnings as the PC display.
Everything comes from the board; the phone's own sensors and GPS are not used.

**Install.** On the phone, turn on USB debugging in the developer options. On a Samsung, first turn off *Auto Blocker*
under Security and privacy. Connect the phone to the PC, answer *Allow* on the phone, and in PowerShell:

```
cd android
$env:JAVA_HOME = "C:\Program Files\Android\Android Studio\jbr"
.\gradlew assembleDebug
& "$env:LOCALAPPDATA\Android\Sdk\platform-tools\adb.exe" install -r app\build\outputs\apk\debug\app-debug.apk
```

The app is called **AHRS** and is found among the phone's apps. Afterwards turn Auto Blocker on and USB debugging off again.

**Start.** Give the board power, turn on Bluetooth, open the app and allow *nearby devices*. It finds the board by itself:
do not pair. Only one receiver at a time can use Bluetooth, but the PC can be connected by USB meanwhile.

**Keys.** LEVEL, LEVEL CLR and HDG SYNC must be held for one second, so that a touch by mistake changes nothing. The answer
stands above the keys. These corrections are kept in the phone and are not shared with the PC. All keys, and the
connection by cable, are described in [android/README.md](android/README.md).

## Wind and airspeed

`WIND` and `TAS` are worked out by the filter from GPS, heading and turns. They are marked `EST` because no sensor
measures them. The wind is the direction it blows from, relative to true north; TAS is the true airspeed.

**Never use this airspeed to stay clear of a stall.** It assumes a steady wind, so it misses gusts and wind shear, which
are what matters then. It is also not the indicated airspeed, which is lower the higher you fly.

- It is only shown in the air, with GPS, and while the filter's own doubt is below 2.5 m/s (5 knots). Otherwise `---`.
- It needs turns. After a few minutes straight ahead it goes back to `---`; a turn or two brings it back.
- In simulated flights 95 % of the shown airspeeds were within 5 km/h, the worst was 12 km/h off. With real glider
  flights and simulated sensors, 95 % were within 3 km/h and the worst was 9 km/h off.

## Known limits

Without GPS, these can give a wrong horizon **without a warning** (found in the simulator):

- very strong vibration or turbulence
- starting the system during the take-off run
- a sudden step in the gyro's zero point

Also:

- A strong magnetic field near the sensor can turn the heading far off. `COMPASS DISTURBED` and
  `HEADING UNCERTAIN` catch many such cases but not all. In straight flight, or before the first turn of 60°, a
  disturbed compass is not noticed.
- When the compass suddenly disagrees by more than 10°, the gyro carries the heading for up to a minute and
  `COMPASS DISTURBED` is shown. If the compass does not come back, the heading then follows it slowly.
- Without GPS the horizon can be 5° off for minutes, and the heading 15 to 20° (simulated). A small error in pitch
  makes about three times that error in the compass heading at our latitude.
- After a landing without GPS the horizon can be up to about 2.5° off for some minutes.
- GPS velocity that arrives 0.5 s late without the filter knowing gives a wrong horizon. The age is therefore measured
  with the time pulse: 51 to 66 ms on the bench.
- The track (`TRK`) is relative to true north, the heading to magnetic north.

## Test

| Command (`.venv\Scripts\python ...`) | Checks |
|---|---|
| `display\test_display.py`, `display\test_calibrate.py` | Display logic and calibration |
| `test\host\run.py` | Unit tests of the C code on the PC, and its packets against the Python code |
| `sim\run.py --quick` | The filters on simulated flights, some seconds. Read the table: large errors give no exit code |
| `sim\attack\regress.py` | Failures found earlier |
| `android\test\run.py` | The app's calculations against the PC display |
| `tools\lint.py` | C and Python lint; build the firmware first. `--py` checks only Python |

Tests on the board, in the ESP-IDF environment: `python test\target\run.py COM12`. They replace the firmware, so flash
the main project again afterwards.

## Find your way in the code

| Folder | Contents |
|---|---|
| `main/` | Start-up: drivers and pins |
| `components/ahrs_task/` | Sensor loop, fault handling, packets to the PC |
| `components/nav_core/` | The filters, in plain C. The board runs `engine_eskf*.c`; the others are for comparison |
| `components/imu_lsm6dsox/`, `mag_lis3mdl/` | Sensor drivers |
| `components/gnss_ubx/` | GPS receiver: set-up, messages, time pulse |
| `components/calib/`, `link/` | Calibration storage, USB packets |
| `display/` | PC display, calibration tool, packet decoder |
| `sim/` | Flight simulator, attack tests, comparison with PX4, ArduPilot and VQF |
| `test/` | Unit tests: `cases/`, run on the board by `target/` and on the PC by `host/` |
| `components/ble_link/` | The same packets over Bluetooth LE, to one phone |
| `android/` | The display as an app for a phone, over Bluetooth or a cable ([README](android/README.md)) |
| `cad/airdata/` | Air data board and pressure block, drawn but not built ([README](cad/airdata/README.md)) |
| `tools/`, `docs/` | Lint, documents |

## Documents

- [Technical description, Word](docs/AHRS_Technical_Description.docx) and [PDF](docs/AHRS_Technical_Description.pdf): how
  it works, test results and limits
- [PLAN.md](PLAN.md): the original plan and milestones
- [sim/README.md](sim/README.md): the simulator and how to read its results
- [CLAUDE.md](CLAUDE.md): coding rules

## Licence

GPL-3.0-or-later, see [LICENSE](LICENSE). Code from other projects in `sim/bench/third_party/` keeps its own licence, see
[SOURCES.md](sim/bench/third_party/SOURCES.md). It is not part of the firmware.

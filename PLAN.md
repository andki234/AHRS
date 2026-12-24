# AHRS / INS on ESP32-S3: plan

This is the original plan from 2026-12-23. Some details have changed since; the present state is in [README.md](README.md).

An ESP32-S3 board reads an IMU and a GPS receiver, estimates attitude, heading, velocity and position, and sends them over USB to a Python instrument display on a PC.

**Safety limit:** experimental equipment for a real aircraft. It is never the primary attitude reference, and it is not certified. Every output carries a validity flag, and the display must show a failure rather than an old or doubtful value.

## 1. Decisions

| Topic | Decision |
|---|---|
| Board | ESP32-S3 DevKit, 32 MB octal flash, 8 MB PSRAM, chip revision v0.1 (read from the board) |
| Framework | ESP-IDF v6.1.1, target `esp32s3` |
| IMU | Adafruit LSM6DSOX (gyro + accelerometer) + LIS3MDL (magnetometer) |
| GPS | u-blox NEO-M9N on a SparkFun breakout (SMA). It replaced the planned EVK-F10N |
| Air data | None. Altitude and vertical speed come from GPS/INS |
| PC link | USB, binary packets |
| Horizon display | Pitch ladder, roll arc, slip ball, rate of turn, bezel with DIM and PITCH SYNC. No battery symbol |
| Navigation display | Speed, track, altitude, heading, position with accuracy, moving map |
| GPS dropout | Position usable for up to 30 s, then flagged invalid |

## 2. What to expect from this hardware

- **It is a GPS-aided INS, not a free-running one.** A 0.5° tilt error alone gives about 40 m position error after 30 s and 150 m after 60 s.
- **Calibration is required.** Typical uncorrected accelerometer offset is ±20 mg, equal to about 1.1° of tilt. Typical gyro offset is ±1 °/s, plus ±0.01 °/s per °C.
- **Attitude degrades without GPS.** In a long coordinated turn the accelerometer cannot tell which way is down, and there is no airspeed sensor to help. After GPS loss the display shows `DEGRADED`, and `FAIL` when estimated attitude error passes a limit.
- **Heading is not track.** GPS gives track over ground. Heading comes from the gyro and magnetometer, and is only as good as the magnetic calibration in the aircraft. At standstill it relies on the magnetometer alone.
- **Altitude is GPS altitude**, not pressure altitude. It must not be used for flight levels or traffic separation, and is labelled `GPS ALT`.

## 3. Hardware

### Wiring

| Signal | ESP32-S3 | Other end |
|---|---|---|
| IMU power | 3V3 | VIN |
| IMU ground | GND | GND |
| I2C data | GPIO8 | SDA |
| I2C clock | GPIO9 | SCL |
| IMU data ready | GPIO10 | INT1 (accel/gyro) |
| GPS to board | GPIO17 (UART1 RX) | TX/SDO |
| Board to GPS | GPIO16 (UART1 TX) | RX/SDI |
| GPS time pulse | GPIO15 | PPS |
| GPS ground | GND | GND |
| GPS power | 3V3 | 3V3 |

- I2C addresses: LSM6DSOX `0x6A`, LIS3MDL `0x1C`.
- The GPS signals are 3.3 V logic. Leave its SPI jumper open, and do not feed its 3V3 pin while its own USB port is connected.
- These pins avoid the strapping pins (0, 3, 45, 46), native USB (19, 20), UART0 (43, 44) and the flash/PSRAM pins (26 to 37).
- Do not use GPIO47 and GPIO48 for 3.3 V signals: this board's flash runs at 1.8 V, and these two pins may follow that voltage.
- The flash is octal, so the build needs `CONFIG_ESPTOOLPY_OCT_FLASH=y` and a 32 MB flash size.
- **Check before connecting EVK pin 2:** the EVK's own USB converter also connects to the receiver's UART. Do not connect the EVK's USB cable while the S3 drives RXD, unless the user guide or a measurement shows that it is safe.
- **Check before powering the EVK from the DevKit:** measure the current drawn from the 5V pin.

### Mounting

- Fix the IMU rigidly near the centre of gravity, away from steel, motors and high-current wires.
- The board prints X to the right, Y up and Z out of the board. Firmware converts this to aircraft axes (X forward, Y right, Z down) with a configurable mounting matrix.
- The distance from IMU to GPS antenna is a setting, because it affects velocity in turns.

## 4. Firmware

| Component | Task |
|---|---|
| `imu_lsm6dsox` | 416 Hz, ±16 g, ±500 °/s, read through the sensor's FIFO |
| `mag_lis3mdl` | Magnetometer at about 80 Hz |
| `gnss_ubx` | Configures the receiver, reads UBX NAV-PVT at 5 Hz, uses the time pulse for timing |
| `calib` | Offsets, scale, mounting and magnetometer calibration, stored in NVS |
| `nav_core` | Attitude and navigation filter. Plain C, no ESP-IDF includes |
| `health` | Sensor checks, filter checks, validity flags |
| `telemetry` | Packets to the PC, commands from the PC |

**GPS rate.** The receiver manages 25 Hz, but the filter is made and simulated for 5 Hz. The configuration is written to RAM only, so the receiver keeps its stored settings.

**Filter.** Error-state Kalman filter with 15 states: attitude, velocity, position, gyro bias and accelerometer bias. GPS position and velocity correct it. The magnetometer corrects heading only, so magnetic disturbance cannot tilt the horizon.

| Mode | Condition | Display |
|---|---|---|
| `ALIGN` | Standing still at start | Attitude hidden, `ALIGN` |
| `INS` | GPS good | Everything valid |
| `COAST` | GPS lost for up to 30 s | Position valid, accuracy figure growing |
| `DEGRADED` | GPS lost for longer than 30 s | Position invalid, attitude shown with a warning |
| `FAIL` | Sensor fault or filter limit exceeded | Red cross over the affected instrument |

**Processor.** The S3 has two 240 MHz cores with single-precision floating-point hardware. Core 1 runs sensors and the filter; core 0 runs USB, logging and the rest. Attitude and position are updated at 416 Hz, and the heavier covariance step at about 100 Hz. Milestone M3 measures this before the full filter is built.

The hardware handles `float` only; `double` is done in software and is slow. The filter therefore uses `float`, with position held as metres from a local origin. Latitude and longitude are kept as integers or `double` outside the fast loop.

## 5. USB protocol

- Uses the DevKit's **native USB port**. Logs go to the separate UART port, so text never mixes with data.
- Each packet has a version, type, sequence number, board timestamp, payload and CRC-16, framed with COBS.

| Packet | Rate |
|---|---|
| Attitude, turn rate, slip, validity | 50 Hz |
| Navigation: position, velocity, accuracy, mode | 10 Hz |
| Health: sensor status, CPU load, dropped samples | 1 Hz |
| Raw sensor data, for recording | Full rate, on request |
| Commands: calibrate, pitch offset, start/stop raw | On request |

## 6. Python display

Proposed packages: **PySide6-Essentials** (drawing and windows) and **pyserial**. Both install on the PC's Python 3.14.

**Horizon window**, drawn as vector graphics to match the reference picture:
- Blue sky, brown ground, yellow aircraft symbol, white pitch ladder and roll arc.
- Slip ball from lateral acceleration, filtered. Turn marks from yaw rate, with standard rate at 3 °/s.
- **DIM** arrows change brightness.
- **PITCH SYNC**: pressing both buttons sets the current pitch as level, limited to ±10°. This is my reading of the picture; correct it if the real instrument works differently.
- No packet for 200 ms: red cross and `NO DATA`.

**Navigation window**
- Heading tape, ground speed, track, GPS altitude, latitude/longitude, estimated accuracy and mode.
- Moving map with the flown path and an accuracy circle. The first version has a plain grid and works offline. Background maps come later.

**Tools**: record to file, replay to the display, and a simulated data source so the display can be built without hardware.

## 7. Milestones

| # | Result | Done when |
|---|---|---|
| M0 | Project skeleton, git, `CLAUDE.md` | Clean build, board boots |
| M1 | Horizon display with simulated data | All elements match the picture; stopped data gives a red cross within 200 ms |
| M2 | IMU data over USB, recording | 1 hour with no lost samples or CRC errors |
| M3 | Filter speed test on the S3 | 15-state step timed; load on core 1 below 50 % |
| M4 | Calibration and live attitude | Within 1° at rest at known angles; under 100 ms from motion to screen |
| M5 | GPS input and navigation window | 5 Hz fixes with correct timing for 1 hour |
| M6 | Full INS filter | Works in replay and in a car |
| M7 | GPS dropout and fault handling | Position error under 100 m after 30 s in 9 of 10 dropouts; each injected fault flagged |
| M8 | Test flight as passenger equipment | Recorded and compared with a reference |

**First goal: M0 to M4**, a live horizon that follows the board.

M8 needs its own plan first: mounting, power, interference with aircraft systems, and approval from whoever is responsible for the aircraft.

## 8. Testing

- `nav_core` unit tests run on the ESP32-S3 (`aprsgw` also tests on its target board): known rotations, coordinated turns, bias, GPS loss, and bad or missing data.
- Recorded raw data can be sent back to the board, so every filter change is tested on the same drives and flights.
- Dropouts are tested by hiding GPS data from the filter during replay and comparing with the real GPS track.
- Python tests cover packet decoding, corrupted packets, and lost connections.

## 9. Choosing the AHRS engine

Goal: get as close as possible to the limit set by this hardware, and measure how close that is.

1. **Competition.** The Kalman and robust engines run on identical simulated flights, then once on held-out flights (`sim/run.py --final`) after both are frozen.
2. **Proven engines.** Compare with ArduPilot EKF3, PX4 EKF2 and VQF on the same flights. Check each licence before any code is copied. If a port is not faithful to the original, say so with the result.
3. **Theoretical limit.** Compare with an ideal filter that knows the simulator's true sensor error statistics.
4. **Attack.** A reviewer who wrote none of the engines looks for bugs and for flights where a wrong horizon is shown as good.
5. **Improve and repeat** steps 1 to 4 with new held-out flights each round, since used ones no longer count as unseen.
6. **On the board.** Speed, stack use and long-run stability on the ESP32-S3, then calibration of the real sensor.
7. **Real recordings.** Car first, then an aircraft beside a trusted instrument.

Order of importance: never show a wrong horizon as good, then availability, then accuracy.

Algorithm work stops when all of these hold on held-out flights:
- no hazard time: tilt error above 5° is never shown as trustworthy
- error is above 3 times the stated sigma less than 1 % of the time
- no proven engine is better on the total, and any single flight type where one is better is explained
- tilt error is within about 20 % of the ideal filter, or the remaining gap is explained

After that, better sensors give more than better maths. Airspeed comes first, because it is what is missing in long turns without GPS.

### No speed limits in the filter

The same program must fit every aircraft from 0 to 300 km/h. The filter, the display and the app neither know nor ask
for a stall speed, a lift-off speed or a type.

| State | Proved by | What the filter then assumes |
|---|---|---|
| Ground | Standing still | No wind on the speed. A side force is a low wing, not a slip |
| Air | 3 s of climb or sink above 1.5 m/s, or 3 s of bank above 10° that is not felt as a side force | It moves along its nose, relative to the air |
| Unsure | Anything else, also GPS speed near zero for 5 s in flight | Both must fit, with more doubt |

Without GPS the vertical speed is the filter's own, and counts only beyond three times its uncertainty. Quiet sensors are
no proof of a landing: a glider in still air is as quiet.

### Wind and airspeed without a sensor

The filter's wind and the airspeed that follows from it are shown, marked `EST`. They are not a guard against a stall.
The limit of 2.5 m/s for the doubt was chosen with `sim/air.py`: at 3 m/s they are shown more often, but the worst error
doubles.

Tried and rejected: remembering the airspeed longer than 300 s after GPS is lost. Gliders gain almost nothing, and an
aeroplane that changes speed gets a worse horizon (up to 6.6° at two hours, partly without a warning; 3.3° now).

### Later: air data board (drawn, not built)

Without GPS nothing limits the filter's speed, and a wrong speed makes a wrong pitch and bank in long turns. Airspeed
gives that limit, the wind, and a proof of flight against a strong headwind. The filter must work without it.

The board and its pressure block are in [cad/airdata/](cad/airdata/README.md). Three Bosch BMP581 measure Pstatic, Ptotal and TE
under one block with nipples for glider hose. Checked in CAD and
simulated in LTspice only. The firmware does not read it yet.

- **Airspeed is Ptotal minus Pstatic.** Zero it before each flight. After that the error is about 17 Pa for 20 degrees of temperature
  change, by calculation from typical data sheet values: 2 km/h at 100 km/h, but 19 km/h near standstill. Not measured.
- **Why not a differential sensor:** rev A had a Honeywell HSC. JLCPCB does not stock it, it needed two hoses on the board, and its
  total error band is ±138 Pa before zeroing.
- **The three sensors share an I2C switch** (TCA9548A, 0x70), because the BMP581 has only two addresses. Use the second I2C bus, so that
  a fault never stops the IMU. If the switch fails, all three pressures are lost.

It also needs a pitot and a static tube outside the cabin.

### Bench test: a tilt must not turn the heading

1. Away from the desk, speakers and steel. Calibrate the compass, wait 1 minute after the start, note the heading.
2. Tip the sensor 20° to the side in about 2 s along a fixed edge, so that it does not turn. Hold 1 minute. Tip back.
3. Repeat to the other side.

Allowed: 3° at once (the gyro alone), 8° after the minute (the compass has had its say), 3° when back. More at once is a
fault in the program; more after the minute is the calibration or iron nearby.

## 10. Approvals and open points

1. **Python packages:** OK to use PySide6-Essentials and pyserial?
2. **Licence:** same as `aprsgw` (GPL-3.0)?
3. **PITCH SYNC:** is the behaviour in section 6 right?
4. **Map background:** is a plain grid enough at first?
5. **Aircraft type:** needed later for vibration, sensor ranges and mounting. ±16 g leaves room for vibration on top of a 5 g bump; ±500 °/s suits normal light-aircraft flying, not aerobatics.

## Sources

- [EVK-F10N user guide](https://content.u-blox.com/sites/default/files/documents/EVK-F10N_UserGuide_UBXDOC-963802114-12252.pdf): connector, logic level, cable length
- [NEO-F10N data sheet](https://content.u-blox.com/sites/default/files/documents/NEO-F10N_DataSheet_UBX-23002117.pdf): navigation rates
- [LSM6DSOX data sheet](https://cdn.sparkfun.com/assets/6/f/b/6/b/lsm6dsox.pdf): offsets, drift, timestamps
- [Adafruit pinout guide](https://learn.adafruit.com/st-9-dof-combo/pinouts): IMU pins and addresses
- Board details: read from the connected board with `esptool` and `espefuse`, 2026-12-23. The ESP32-S3 pin restrictions still need checking against the module data sheet before wiring

# Interfaces between the boards

Interface control document. Owner: interface-engineer. Version 1, 2026-12-25.
Sensor settings are in `AIRDATA_SENSOR_SETTINGS.md`.
**Never a primary flight reference.**

Marks: **FW** = in today's firmware. **PLAN** = proposed here, not built. **calc** = calculated.
**sim** = LTspice model. **assumed** = no source yet.
Nothing here was measured by the author. Sources are at the end, as [n].

## 1. Rules

1. The attitude needs only the S3, its supply and the IMU link. Everything else may fail without stopping it.
2. The air data has its own I2C controller, its own task and, before flight, its own current-limited supply.
3. Every transfer has a time limit. Data that is not new is shown as lost, never as a value.

## 2. Verdict: the I2C switch stays

Agreed with algorithm-engineer on the message board, 00:23 to 00:26: **keep the TCA9548A, no change to the board.** All by
calculation. Need: 50 Hz, at most 5 ms between Pstatic and Ptotal, 20 ms for TE.

| Option | Result |
|---|---|
| **TCA9548A, 200 kHz** | **Chosen to start with.** 3.1 ms a cycle, 15 % of the bus (calc). 4 wires |
| TCA9548A, 400 kHz | 1.5 ms, 8 % (calc). Limit of the switch [1, p1]. Only after the edges are measured |
| TCA9548A, 1 MHz | Not allowed: 0 to 400 kHz [1, p1] |
| 0x46 and 0x47 on both S3 buses | No. One pressure would share the IMU's bus, and could stop the attitude |
| SPI, three chip selects | Fast, but 8 wires and a new board. 12 MHz only up to 80 pF [2, p11] |
| Microcontroller on the board | For a cable much longer than 1 m. One more program to write and test |

The weak point: a sensor that holds the bus takes all three pressures with it. RESET of the switch is only pulled up and
is not on J1. The attitude is not affected. Two ways to recover were compared. **The customer chose B** on 2026-12-25:

| | A: RESET as pin 5 of J1 | B: switched 5 V at the dev board end |
|---|---|---|
| Change | Air data board: 5-pin J1, 5-wire cable | None on the air data board. A place for the switch is needed |
| Channel shorted or sensor hung | Close all channels, use the other two | The same, and a hung sensor restarts |
| 5 V short in the cable | No help: add 47 ohm 1 W in the 5 V wire | Limited by the switch |
| Pin | GPIO6 | GPIO6 |

**Until the carrier board with the switch exists, there is no recovery**: the power must be cut by hand.

## 3. All links

| # | From - to | Bus, controller | S3 pins | Rate | Load (calc) | State |
|---|---|---|---|---|---|---|
| 1 | S3 - IMU and compass | I2C, `I2C_NUM_0`, 400 kHz | 8, 9 | 416 Hz, 80 Hz | 20 % | FW |
| 2 | S3 - GPS | UART1, 38400 baud | 16, 17, 15 | 5 Hz | 13 % | FW |
| 3 | S3 - air data | I2C, `I2C_NUM_1`, 200 kHz | 4, 5, 6 | 50 Hz | 15 % | PLAN |
| 4 | S3 - PC | USB Serial/JTAG, native port | 19, 20 | 52 Hz attitude | About 16 kB/s | FW |
| 5 | S3 - phone or PC | Bluetooth LE, one listener | Radio | As USB | About 16 kB/s | FW |
| 6 | S3 - PC, log only | UART0, 115200 baud | 43, 44 | Events | Small | FW |

Every signal is 3.3 V. The S3 has 2 I2C controllers, 3 UARTs, 1 TWAI, and SPI2 and SPI3 free for use [3].
With link 3, **both I2C controllers are taken**. Later sensors use SPI or UART.

Load 1: 417 Hz x 2 words x 7 bytes, a status read 200 times a second, the compass 100 times a second: 80 kclock/s.
Load 2: 100 bytes a fix. At 10 Hz 26 %, at 25 Hz 65 %. A faster rate then needs a higher baud rate for latency.

## 4. Pins of the ESP32-S3

Header places are for the Espressif DevKitC-1 v1.1 [4]. The customer's board matches it (photo and read over USB, 2026-12-25).

| GPIO | Header | Use | State |
|---|---|---|---|
| 4 | J1-4 | Air data SDA | PLAN, as the README suggests |
| 5 | J1-5 | Air data SCL | PLAN, as the README suggests |
| 6 | J1-6 | `AIR_PWR_EN`: 5 V to the air data board, high = on, pull-down outside | PLAN, see section 2 |
| 7 | J1-7 | `AIR_PWR_FAULT`, input from the same power switch | Reserved |
| 8 | J1-12 | IMU and compass SDA | FW |
| 9 | J1-15 | IMU and compass SCL | FW |
| 10 | J1-16 | IMU INT1, data ready | Reserved. In PLAN.md, not used by the firmware |
| 11, 12, 13, 14 | J1-17 to 20 | SPI2: MOSI, SCK, MISO, CS, for a better IMU or a logger | Reserved |
| 15 | J1-8 | GPS time pulse, input with pull-down | FW |
| 16 | J1-9 | UART1 TX, to GPS RX | FW |
| 17 | J1-10 | UART1 RX, from GPS TX | FW |
| 1, 2 | J3-4, 5 | UART2 or TWAI (CAN), for a remote sensor board | Reserved |
| 18, 21 | J1-11, J3-18 | None | **Free** |
| 39 to 42 | J3-9 to 6 | External JTAG | Free if JTAG is not needed |
| 38 | J3-10 | RGB LED, printed "RGB@IO38" on our board | Not free |
| 19, 20 | J3-20, 19 | USB | FW, do not use for anything else |
| 43, 44 | J3-2, 3 | UART0, log | FW, do not use for anything else |
| 0, 3, 45, 46 | J3-14, J1-13, J3-15, J1-14 | Strapping pins | **Forbidden** for external circuits |
| 26 to 37 | 35 to 37 on J3 | Octal flash and PSRAM | **Forbidden** |
| 47, 48 | J3-17, 16 | 1.8 V on the WROOM-2 module [5] | **Forbidden** |
| 22 to 25 | - | Do not exist | - |

GPIO1 to 18 have a low glitch of about 60 us at power-up [6, table 2-2]. It does no harm to I2C, and
`AIR_PWR_EN` stays low.

## 5. Addresses and pull-ups

| Bus | Address | Part | Note |
|---|---|---|---|
| `I2C_NUM_0` | 0x1C | LIS3MDL | FW. 0x1E with its jumper [7] |
| `I2C_NUM_0` | 0x6A | LSM6DSOX | FW. 0x6B with its jumper [7] |
| `I2C_NUM_1` | 0x70 | TCA9548A | A0 to A2 at GND |
| `I2C_NUM_1`, channel 0 | 0x46 | BMP581 U4, TE | |
| `I2C_NUM_1`, channel 1 | 0x46 | BMP581 U3, Ptotal | |
| `I2C_NUM_1`, channel 2 | 0x46 | BMP581 U2, Pstatic | |

The customer decided this order on 2026-12-25 for a better layout. Older texts have Pstatic on 0 and TE on 2.
**Test it on the first board**, one port at a time: swapped TE and Pstatic still look believable.

| Bus | Pull-ups | Rise time, limit 300 ns above 100 kHz |
|---|---|---|
| IMU | On the Adafruit board, value not checked, and 45 kohm in the S3 (switched on, FW) | Not measured |
| Air data, cable side | 2.2 kohm on the air data board. **S3 pull-ups off** | 282 ns with 1 m (sim) |
| Air data, each channel | 4.7 kohm on the air data board | At most 75 pF (calc, [1, p21]) |

Low level: with one channel open the driver sinks about 2 mA (calc). Three channels open would need 3.2 mA; the switch
is only specified at 3 mA for 0.4 V. Therefore **one channel at a time**.

## 6. Connectors and cables

**Air data, J1, JST GH, 4 pins (SM04B-GHS-TB).** This order is fixed. J1 may move along the board edge.

| J1 | Signal | DevKit | Between them at the dev board end, PLAN |
|---|---|---|---|
| 1 | 5 V | 5V, J1-21 | Current-limited switch, driven by GPIO6 |
| 2 | SCL | GPIO5 | 100 ohm in series |
| 3 | SDA | GPIO4 | 100 ohm in series |
| 4 | GND | GND, J1-22 | Direct |

- Cable at most 1 m. The simulation assumes 100 pF/m. Keep it away from the radio antenna and power wires.
- Longer than 1 m: do not only lower the clock. 100 kHz is the BMP581's minimum [2, p11]. Measure, or use another bus.
- The DevKit has no JST GH socket. Loose jumper wires are for the bench only: **something must hold the
  plug** (section 11).

**IMU and compass:** VIN to 3V3, GND, SDA to GPIO8, SCL to GPIO9. Short wires, no hot plugging. INT1 is not connected.

**GPS:** 3V3 to 3V3, GND, TX/SDO to GPIO17, RX/SDI to GPIO16, PPS to GPIO15. SPI jumper open. Input pins allow at most
VCC + 0.5 V and 3.6 V [8]. Do not feed its 3V3 pin while its own USB is connected.

**Internal pressure sensor, later on the carrier board:** a BMP581 on a bus where 0x46 is used must have address **0x47**.

**PC:** the native USB port. It also powers everything. **Phone:** no wire.

## 7. Power

| Board | Source | Current | Basis |
|---|---|---|---|
| DevKit | USB 5 V, or 5V pin | Supply must give at least 500 mA at 3.3 V | Module data sheet [5] |
| IMU and compass | DevKit 3V3 | About 1 mA. Gyro and accelerometer 0.55 mA [9] | Compass and regulator assumed |
| GPS | DevKit 3V3 | 36 mA tracking, 50 mA acquiring, 100 mA peak | [8], at 3.0 V. **Antenna extra, unknown** |
| Air data | DevKit 5V, own 3.3 V regulator | At most about 8 mA. Limit it to 150 mA | calc by electronics-engineer |

- On the DevKitC-1 the 5V pin is the net after the USB diode (1N5819), and **the same net feeds the 3.3 V regulator**
  [4]. A short circuit in the air data cable therefore stops the S3 and the attitude (by reading the schematic, not
  tested). The filter on the air data board does not help, because it comes after J1.
- The 3V3 pin has the same weakness for the IMU and GPS wires. Keep these short and fixed.
- Use one source at a time: Espressif lists USB, 5V pin and 3V3 pin as alternatives.
- Total from USB: not measured. Measure with GPS acquiring and Bluetooth sending.

## 8. Start-up, time limits and recovery

**Order today (FW, `main.c`):** USB, I2C bus 0, Bluetooth, GPS, sensor task. Only USB, bus 0 and the task may stop
the start.

**Air data, PLAN:** last. Its own task on **core 0**, priority 4, below Bluetooth sending (5) and far below attitude
(17, core 1). The task installs the I2C driver itself, so that its interrupt also runs on core 0.
Steps: 5 V on, wait 20 ms, find 0x70, then for each channel check CHIP_ID and STATUS and write the settings.

| Link | Time limits | Recovery |
|---|---|---|
| IMU | 20 ms a transfer. Lost after 100 ms | Bus reset and new start every 100 ms (FW) |
| Compass | 20 ms a transfer. Lost after 100 ms | New start once a second (FW) |
| GPS | Never waits. Silent after 2 s | Setup sent again once a second (FW) |
| USB, Bluetooth | Never wait | Packets dropped and counted (FW) |
| Air data | 10 ms a transfer. Lost after 100 ms | Steps below (PLAN) |

**Air data after a fault:**

1. Any error: close all channels. The driver gives the same code for NACK and timeout [3], so the switch decides. If it
   answers, one sensor is at fault: skip it, go on with the others, try it again once a second.
2. The switch does not answer: the bus is at fault. `i2c_master_bus_reset()` starts 9 clocks, which can free a
   half-finished read. On the S3 it returns at once, even if the bus is still held [3]: wait 2 ms, then read both pins.
3. Still held, and only with the 5 V switch: 5 V off, **the S3's pull-downs on for 3 s**, 5 V on, wait 20 ms, pull-downs
   off, full start. The switch resets below 0.8 V [1, p6]. With 45 kohm pull-downs the rail falls in 0.3 to 0.6 s (calc
   in the plan), released in 2 to 16 s (calc by electronics-engineer). Do not drive the pins low as GPIO: that
   disconnects the I2C controller from them, and the bus reset does not connect it again [3].
4. The bus fails twice with the same channel open, and no good read from it in between: leave that channel closed until
   the next power-up and use the other two, if the bus came free again.
5. At most one attempt a second, with a pause between. After a NACK the driver can spin for one more time limit, 10 ms
   [3], and the watchdog also watches the idle task of core 0: 3 s without a pause **restarts the board, attitude
   included**.
6. Without the board SCL and SDA float. While the air data is lost, the S3's pull-downs are on: SCL low means no board,
   no power or a short, and no transfer is tried. They are off in normal use.

- Pstatic and Ptotal must both be new for an airspeed. TE alone may be lost without touching the airspeed.
- Do not add the air data task to the task watchdog: a fault there must not restart the board.
- While the 5 V is off, SDA and SCL are low or without pull-up, never high. The BMP581 can be damaged
  by a high pin without supply [2, p15]; the open switch protects it, but do not rely on that alone.

## 9. Timing and time stamps

All times are `esp_timer_get_time()` in us. No link needs a common clock between boards.

| Link | Stamp | State |
|---|---|---|
| IMU | Counted from the true sample rate, FIFO read every 5 ms. Packets carry the time of sending | FW |
| Compass | Time of reading, up to one sample old (12 ms) | FW |
| GPS | Time pulse on GPIO15 by interrupt. Without it an age of 0.1 s is assumed | FW |
| Air data | Trigger time + 5.2 ms, at most 1.7 ms wrong (calc by algorithm-engineer). Goal: 2 ms | PLAN |

If something on core 0 delays the task, so that the triggers of Pstatic and Ptotal are over 1.5 ms apart, that pair is
not used for airspeed.

**Air data cycle, every 20 ms** (settings by algorithm-engineer: forced mode, OSR_P 8x, OSR_T 1x, no filter):

| Step, for each sensor in turn | Clocks | All three at 200 kHz |
|---|---|---|
| Open channel, read 0x1D to 0x27 in one burst | 20 + 129 | 2.24 ms |
| Open channel, start the next measurement | 20 + 29 | 0.74 ms |
| Close all channels, once | 20 | 0.10 ms |
| **Sum** | **614** | **3.1 ms** and the driver's time (assumed under 1 ms) |

- The burst ends with INT_STATUS. `drdy` = 1, and read at least 12 ms after the trigger: the value is new. `por` = 1:
  the sensor has restarted, set it up again.
- Pstatic and Ptotal are at most 3.6 ms apart, worst case at 200 kHz (calc by algorithm-engineer). The limit is 5 ms.
- A result is ready at most 9.7 ms after its trigger. No interrupt wire is needed.

## 10. What each fault leads to

Rows on air data are PLAN and **not tested**.

| Fault | Attitude | The rest |
|---|---|---|
| Air data cable pulled out, or SCL or SDA broken | Goes on | Pressures lost within 100 ms, back by themselves |
| SCL or SDA short to GND, or one sensor holds the bus | Goes on | All three pressures lost. Step 3 or 4 above |
| **5 V short to GND in the cable** | **Stops**, unless the current-limited switch is fitted | All is lost |
| **5 V on SCL or SDA** | **S3 may be damaged**: inputs allow VDD + 0.3 V [6] | 100 ohm: about 10 mA (calc) |
| Only GND broken in the cable | Believed to go on. Current may flow in SCL, SDA | Pressures lost. Check |
| IMU cable or bus 0 fault | **`FAIL`** after 0.1 s | Compass lost too. The filter bridges 1.2 s without aligning |
| Compass alone fails | Goes on, heading gets doubtful | |
| Compass holds bus 0 low | **`FAIL`**: it shares the bus with the IMU | |
| GPS cable open | Goes on, position lost after 30 s | |
| GPS 3V3 short to GND | **Stops** | All is lost |
| PC or phone gone | Goes on | Packets dropped. **USB may also be the power** |

## 11. Questions, as they stood on 2026-12-25

State of each one: [STATUS.md](team/STATUS.md), the only list of decisions. Number 5 is answered there, row 7.

| # | Question | Advice |
|---|---|---|
| 1 | RESET wire (A) or switched 5 V (B)? | **Decided: B** |
| 2 | Current-limited 5 V switch and two 100 ohm at the dev board end? | Yes, before flight. Not for the bench |
| 3 | Where do they and the JST GH socket sit? | A small carrier board that holds DevKit, IMU, GPS and plugs |
| 4 | Channels 0 and 2 swapped for a better layout? | **Decided: yes** |
| 5 | Which dev board is it exactly, v1.0 or v1.1 or a copy? | Read the print, take a photo |
| 6 | Supply in the aircraft? | Not decided anywhere. Needed before a flight test |

Prefer a switch that discharges its output. The type is for electronics-engineer to choose. Simplest protection without
a switch: 47 ohm 1 W in the 5 V wire, at most 0.11 A into a short, 0.38 V lost at 8 mA (calc by electronics-engineer).

A new LINK packet for the pressures (about 3 kB/s at 50 Hz, calc) needs a new `LINK_VERSION`, now 8. The PC and Android
programs must follow.

## 12. Must be measured

1. Rise time of SDA and SCL at both ends with the real cable, at 200 and 400 kHz. Limit 300 ns, margin only 18 ns (sim).
2. The same on the IMU bus with the wires in use.
3. Current from USB, voltage at the 5V pin with everything running, and the GPS antenna's current.
4. Time of one air data cycle, and largest delay of the 5 ms attitude loop, with and without faults.
5. Each fault in section 10, on the bench: pull the plug, short SDA and SCL to GND, hold one channel.
6. Time, with the S3's pull-downs on, from 5 V off until the 3.3 V on the air data board is under 0.8 V.

## 13. Contradictions found

1. PLAN.md says that the second I2C bus keeps faults away from the IMU. True for the bus,
   **not for the shared 5 V**.
2. PLAN.md wires IMU INT1 to GPIO10. The firmware does not use it, and README.md does not list it.
3. PLAN.md still warns about the EVK board, which the NEO-M9N replaced.
4. `main.c` turns on the S3's pull-ups for bus 0. Do not copy that to bus 1.

## Sources

1. TI TCA9548A, SCPS207H. 2. Bosch BMP581, BST-BMP581-DS004-13. Both in `cad/documents/`.
3. ESP-IDF v6.1.1: `soc/esp32s3/include/soc/soc_caps.h`, `esp_driver_i2c/i2c_master.c`.
4. Espressif: ESP32-S3-DevKitC-1 v1.1 user guide and schematic V1.1 (2022).
5. Espressif: ESP32-S3-WROOM-2 data sheet v1.7. 6. Espressif: ESP32-S3 series data sheet, tables 2-2 and 5-4.
7. Adafruit pinout guide, ST 9-DoF combo. 8. u-blox NEO-M9N-00B data sheet, UBX-19014285.
9. ST LSM6DSOX data sheet. Simulation: `cad/airdata/sim/i2c.cir`. Firmware: `main/`, `components/`.

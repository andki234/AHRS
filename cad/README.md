<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Hardware

The boards of the [AHRS](../README.md), how they are wired, and the drawings of our own air data board.

> **Never a primary flight reference.** The attitude part runs on the bench. The air data board exists only as drawings:
> it has not been built, measured or ordered.

![The air data board under its pressure block with three hose nipples](airdata/assembly.png)

*The air data board and its pressure block. Computer picture.*

## Overview

```mermaid
flowchart LR
    IMU["Gyro, accelerometer, compass<br>LSM6DSOX + LIS3MDL"] -- "I2C bus 0" --> S3["ESP32-S3 DevKit"]
    GPS["GPS<br>NEO-M9N"] -- "UART + time pulse" --> S3
    AIR["Air data board<br>3 x BMP581"] -. "I2C bus 1, planned" .-> S3
    S3 -- "USB" --> PC["Display on a PC"]
    S3 -- "Bluetooth" --> PHONE["Android app or PC"]
```

| Board | Job | State |
|---|---|---|
| ESP32-S3 DevKit, 32 MB octal flash | Reads the sensors, calculates, sends | Works on the bench |
| Adafruit LSM6DSOX + LIS3MDL | Gyro, accelerometer, compass | Works on the bench |
| SparkFun NEO-M9N, active antenna | Position, speed, time | Works, tested standing still only |
| [Air data board rev A.02](airdata/README.md) | Static, total and TE pressure | Drawn and checked on the computer. The firmware does not read it yet |
| [Pressure block rev A.02](MECHANICS.md) | Leads three glider hoses to the sensors | Drawn. [Design in Word](airdata/block/MECHANICAL_DESIGN.docx) (still rev A.01), [prompt for the order](airdata/block/ORDER_PROMPT.md), [one-piece 3D print for the bench](airdata/block/print/README.md) |
| Carrier board at the DevKit | Holds the plugs, limits the current to the air data board | **Not designed** |

## Wiring

All signals are 3.3 V. The ESP32-S3 does not tolerate 5 V on its pins.

| Board | Pin | ESP32-S3 |
|---|---|---|
| Gyro, accelerometer, compass | VIN | 3V3 |
| | GND | GND |
| | SDA | GPIO8 |
| | SCL | GPIO9 |
| GPS | 3V3 | 3V3 |
| | GND | GND |
| | TX/SDO | GPIO17 |
| | RX/SDI | GPIO16 |
| | PPS | GPIO15 |
| Air data board, planned | J1-1, 5 V | 5V, through a current limit |
| | J1-2, SCL | GPIO5 |
| | J1-3, SDA | GPIO4 |
| | J1-4, GND | GND |

- **Do not use** GPIO0, 3, 45 and 46 (start-up), 19 and 20 (USB), 26 to 37 (flash and PSRAM), 43 and 44 (log), 47 and 48 (may be 1.8 V).
- Do not feed the GPS board's 3V3 pin while its own USB cable is connected.
- Mount the sensor board with its Y arrow forward, X arrow to the right and parts up, away from steel, loudspeakers and
  high currents.
- Every pin, address, cable and supply: [INTERFACES.md](INTERFACES.md).

## Air data board

| | |
|---|---|
| Size | 70 x 40 mm, 4 layers |
| Sensors | 3 x Bosch BMP581 behind an I2C switch, TCA9548A |
| Supply | 5 V in, own 3.3 V regulator and a filter for each sensor |
| Hoses | 5 mm inside, the usual size in gliders. 3/16 inch fits too, 6 mm and 1/4 inch do **not**. Calculated, not tried ([AVIONICS.md](AVIONICS.md)) |
| Assembly | JLCPCB fits every part. Block, O-rings and nipples are fitted by hand |

The checks on the computer give no faults: electrical rules, design rules, board against schematic, and the LTspice
simulations. They do not replace a test of a real board.

**Open the drawings** with KiCad 10: [`airdata/pcb/`](airdata/pcb/). Without KiCad: the
[schematic as PDF](airdata/production/airdata-schematic.pdf) and a [picture of the board](airdata/production/board-top.png).

**After a change**, run the checks and make the production files again:

```
.venv\Scripts\python cad\airdata\export.py
.venv\Scripts\python cad\airdata\sim\run.py
```

## Before it can be used

1. **Before an order:** draw the panel of two boards, and decide which way the unit is mounted. With the board above the
   block, the hoses come in the same order as on LXNAV S8x and S10x.
2. **Before it is read:** write the firmware ([plan](AIRDATA_SOFTWARE_PLAN.md)).
3. **Before it flies:** design the carrier board. Without its current limit, **a short circuit in the air data cable can stop
   the ESP32-S3, and with it the attitude.** Then test a real board: supply, leaks, and one port at a time.

Open decisions: [team/STATUS.md](team/STATUS.md).

## Documents

| Document | Read it for |
|---|---|
| [HARDWARE_DESIGN.md](HARDWARE_DESIGN.md) | **Pinout of every part**, values with reasons, board rules, limits, decisions |
| [HARDWARE_DESIGN.docx](HARDWARE_DESIGN.docx) | **Still the older rev C.** The design in depth, as a Word document: calculations, pictures, full parts list, assembly and tests |
| [REQUIREMENTS.md](REQUIREMENTS.md) | Every requirement, how it is met, and what is still open |
| [airdata/README.md](airdata/README.md) | Ordering, assembling, connecting and testing the air data board |
| [INTERFACES.md](INTERFACES.md) | Pins, buses, addresses, cables, supply, faults |
| [MECHANICS.md](MECHANICS.md) | Dimensions of block, seals and screws |
| [AVIONICS.md](AVIONICS.md) | Hoses, nipples and installation in a glider |
| [ELECTRONICS_REVIEW.md](ELECTRONICS_REVIEW.md) | Review of the schematic |
| [AIRDATA_SENSOR_SETTINGS.md](AIRDATA_SENSOR_SETTINGS.md) | Sensor settings, noise and timing |
| [AIRDATA_SOFTWARE_PLAN.md](AIRDATA_SOFTWARE_PLAN.md) | Plan for the firmware |
| [JLCPCB_ORDERING.md](JLCPCB_ORDERING.md) | How to order, and what can go wrong |
| [SCHEMATIC_RULES.md](SCHEMATIC_RULES.md) | How schematics are drawn here |
| [documents/README.md](documents/README.md) | List of data sheets. The PDF files are not in git, because they belong to their makers |
| [check.py](check.py) | One command that checks board, order files, 3D models and documents. Writes nothing |
| [TEAM_PROMPT.md](TEAM_PROMPT.md) | How the agents work, with a [chart](team/TEAM.pdf) |

Licence: GPL-3.0-or-later, as the rest of the project.

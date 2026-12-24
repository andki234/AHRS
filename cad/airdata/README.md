# Air data board and pressure block

Measures static pressure, total energy pressure for a glider variometer, and pitot minus static.
**Never a primary flight reference. Do not connect it to a pitot or static line that a certified or primary instrument uses.**

**Status: rev A, drawn and checked on the computer. Nothing has been built or measured, and the firmware does not read this board yet.**

![Board and block](assembly.png)

## What it is

| Part | Job | I2C address | From the data sheet |
|---|---|---|---|
| U2, Bosch BMP581 | Static pressure | 0x46 | 30–125 kPa, typical noise 0.08 Pa RMS, typical absolute error ±30 Pa |
| U3, Bosch BMP581 | TEK tube, for the variometer | 0x47 | The same |
| U4, Honeywell HSC, ±1 psi | Pitot minus static | 0x28 | ±6.9 kPa, total error band ±1 % of span |

- 0.08 Pa is about 7 mm of height near sea level. The variometer needs that; the hoses and the TEK tube will add more noise.
- ±6.9 kPa is about 380 km/h at sea level. The error band is ±138 Pa, about 54 km/h at standstill: **zero it before each flight.**
- **No TEK tube:** connect the TEK port to the static hose with a T-piece. The two sensors then check each other.
- The board has its own 3.3 V regulator, and a filter for each sensor.

## Folders

| Path | Contents |
|---|---|
| `pcb/` | KiCad 10 project: schematic, board, own symbols, footprints and 3D models |
| `block/` | `airdata_block.sc` (SolidCraft, the source), STEP file, drawing with the threads |
| `production/` | Files for JLCPCB, schematic as PDF, picture. Made by `python cad/airdata/export.py`: do not edit |

## Order

Prices and stock change. All 19 parts on the list were in stock at JLCPCB on 2026-12-24.

**1. Board with parts (JLCPCB, PCB assembly)**

1. Upload `production/airdata-gerbers.zip`. 2 layers, 70 x 62 mm, 1.6 mm, 1 oz. **Surface: ENIG**, because the pads of the
   BMP581 are small and must be flat. **Via covering: plugged**, if offered.
2. Choose assembly of the top side. Upload `airdata-bom.csv` and `airdata-positions.csv`.
3. **Check pin 1 of U1, U2, U3, D1 and J1 in the preview.** JLCPCB's own models are sometimes turned compared with KiCad's.
   The dot beside U2 and U3 is pin 1. Correct the turn in the preview.
4. Ask for **no board washing** in the remarks: the BMP581 has an open hole and must not get wet.

**2. Block (JLCCNC, CNC machining)**

Upload `block/airdata_block.step` and `block/airdata_block-drawing.pdf`. Material **POM, black**. Say that it has threads:
5 x M5 and 4 x M3, see the drawing. Machined POM is chosen instead of 3D printing because it is airtight and holds a thread.

**3. Buy elsewhere**

| Part | Number | Note |
|---|---|---|
| Speed sensor | 1 | `HSCDRRT001PD2A3` (through-hole). The board also takes `HSCMRRN001PD2A3` (surface mount) |
| O-ring 8 x 1.5 mm, NBR 70 | 2 | Squeezed 23 % |
| M5 barbed fitting with a sealing ring, for 3 mm OD hose | 2 | For example Festo CN-M5-PK-2 (19521) |
| M5 barbed fitting for the hoses of the aircraft | 3 | For example Festo CN-M5-PK-4 (12256) for 6 mm OD hose |
| Silicone hose, 1.5 mm inside | 10 cm | From the block to the speed sensor, two pieces |
| Screw M3 x 6 | 4 | Through the board, into the block |
| Cable, JST GH 4 pins | 1 | Pin order below |

Code of the speed sensor: `001PD` ±1 psi, `2` I2C at 0x28, `A3` 3.3 V. **An `A5` sensor is for 5 V and is wrong here.** The letter
after `RR` is `N` (dry air), `T` (stands moisture on port 1), or `D` and `V` (the same two with fault diagnostics, which is
better if you can get them).

## Assemble

1. Solder U4 by hand, hose ports towards the block. Pin 1 is at the dot. Do not wash the board.
2. Look at the ring areas around U2 and U3. They must be clean and without scratches.
3. Put the O-rings in the block. Put the block on the board, between the two corner marks. Tighten the four M3 screws
   crosswise, by hand (the threads are plastic).
4. Screw in the M5 fittings by hand, then at most a quarter of a turn.
5. Hoses from the front of the block to U4: static to **P2** (lower port), pitot to **P1** (upper port). They do not cross.

Dots on top of the block: **1 static, 2 pitot, 3 TEK**.

Mount the block with the hoses from the aircraft leaving downwards, or with a water trap in each hose. Water in a channel gives a
wrong pressure.

## Connect

| J1 | Signal | To the ESP32-S3 DevKit |
|---|---|---|
| 1 | 5 V | 5V |
| 2 | SCL | A free pin, suggestion GPIO5 |
| 3 | SDA | A free pin, suggestion GPIO4 |
| 4 | GND | GND |

- Use the second I2C bus of the ESP32-S3, not the bus of the IMU: a fault here must never stop the attitude.
- SDA and SCL are 3.3 V, pulled up on this board with 4.7 kΩ.

## Test before it flies

1. No hoses: 5 V to GND must not be a short circuit. Then 3.3 V over C2, and the addresses 0x28, 0x46 and 0x47.
2. U2 and U3 with open ports must agree within about 60 Pa. Note the difference.
3. **Leak test:** T-piece with a syringe on one port at a time. Change the pressure by at most 2 kPa, close, and watch for a minute. If
   the pressure falls, tighten or change the ring. **Never blow with the mouth or with compressed air.**
4. A small pressure on the pitot port must give a positive speed pressure. Suction on static must do the same.
5. Shine a strong lamp on the board. The pressure must not change: the block must keep light out.

## Checked, and not checked

| Check | Result |
|---|---|
| Electrical rules (ERC), all levels | 0 findings |
| Design rules (DRC), board against schematic | 0 findings, 0 unconnected |
| Block against board and parts in 3D | No overlap, smallest gap in a chamber 0.85 mm |
| Machinability of the block (SolidCraft) | 0 issues. Smallest wall 1.7 mm by calculation; JLCCNC advises 1.5 mm for plastic |
| Tightness, noise, light, temperature, vibration | **Not tested** |
| Part rotation at JLCPCB | **Not checked**: see the preview |

## Sources

- Bosch BST-BMP581-DS004-13: pins (table 28), land pattern (figure 32), 10 Ω in the supply (6.2.5), soldering (8.4)
- Honeywell HSC data sheet 50099148: pins (table 11), pad layout (figure 9), port direction, error band
- [JLCCNC design guideline](https://jlccnc.com/help/article/CNC-Machining-Design-Guideline) and
  [thread guideline](https://jlccnc.com/help/article/Threaded-Hole-Guideline)
- The idea of two absolute sensors and one differential sensor on one board is also used by [OpenVario](https://openvario.de).
  This is an own design: no schematic, layout or code was copied.

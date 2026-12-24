# Air data board and pressure block

Measures the three pressures of a glider: **TE** (total energy, for the variometer), **Ptotal** (pitot) and **Pstatic**.
Each has a barbed nipple for the usual instrument hose, 5 mm inside.
**Never a primary flight reference. Do not connect it to a pitot or static line that a certified or primary instrument uses.**

**Status: board rev A and block rev B, drawn and checked on the computer. Nothing has been built or measured, and the firmware does not read this board yet.**

![Board and block](assembly.png)

## What it is

| Part | Job | I2C address | From the data sheet |
|---|---|---|---|
| U2, Bosch BMP581 | Static pressure | 0x46 | 30–125 kPa, typical noise 0.08 Pa RMS, typical absolute error ±30 Pa |
| U3, Bosch BMP581 | TE, for the variometer | 0x47 | The same |
| U4, Honeywell HSC, ±1 psi | Ptotal minus Pstatic | 0x28 | ±6.9 kPa, total error band ±1 % of span |

- 0.08 Pa is about 7 mm of height near sea level. The variometer needs that; the hoses and the TE tube will add more noise.
- ±6.9 kPa is about 380 km/h at sea level. The error band is ±138 Pa, about 54 km/h at standstill: **zero it before each flight.**
- **No TE tube:** connect the TE port to the static hose with a T-piece. The two sensors then check each other.
- The board has its own 3.3 V regulator, and a filter for each sensor.

## Folders

| Path | Contents |
|---|---|
| `pcb/` | KiCad 10 project: schematic, board, own symbols, footprints and 3D models. The 3D view also shows the block and nipples from `block/` |
| `block/` | Block and hose nipple: `.sc` (SolidCraft, the source), STEP file, drawing with the threads |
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

**2. Block and nipples (JLCCNC, CNC machining)**

| Part | Number | Material | Upload from `block/` |
|---|---|---|---|
| Block | 1 | **POM, black** | `airdata_block.step`, `airdata_block-drawing.pdf` |
| Hose nipple | 3 | **Aluminium 6061** | `hose_nipple.step`, `hose_nipple-drawing.pdf` |

Say that the parts have threads, see the drawings: the block has 3 x G1/8, 2 x M5 and 4 x M3, the nipple has G1/8 outside. Machined POM
is chosen instead of 3D printing because it is airtight and holds a thread.

**Before you order, measure your hose and an old nipple.** The nipple has barbs of 6.2 mm for a hose with 5 mm inside. That is the
size of common glider tubing, not a size measured on another instrument.

**3. Buy elsewhere**

| Part | Number | Note |
|---|---|---|
| Speed sensor | 1 | `HSCDRRT001PD2A3` (through-hole). The board also takes `HSCMRRN001PD2A3` (surface mount) |
| O-ring 8 x 1.5 mm, NBR 70 | 2 | Squeezed 23 % |
| Flat sealing washer 10 x 13.5 x 1 mm, nylon or fibre | 3 | Between nipple and block |
| Hose, 5 mm inside, 8 mm outside | As needed | The usual glider instrument hose |
| M5 barbed fitting with a sealing ring, for 3 mm OD hose | 2 | For example Festo CN-M5-PK-2 (19521). Only for the two short hoses on the board |
| Silicone hose, 1.5 mm inside | 10 cm | From the block to the speed sensor, two pieces of about 3 cm |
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
4. Put a washer on each nipple. Screw the nipples and the two M5 fittings in by hand, then at most a quarter of a turn. The nipple has
   flats for a 7 mm spanner. Hold the nipple with it when you pull a hose off.
5. Short hoses from the front of the block to U4: Pstatic to **P2** (lower port), Ptotal to **P1** (upper port). They do not cross. They
   go down about 10 mm: make sure that they do not fold.

Seen from the hose side the nipples are, from left to right: **TE, Ptotal, Pstatic**. The names are engraved on top of the block. On the board
the same three are called TEK, PITOT and STATIC.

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
4. A small pressure on Ptotal must give a positive speed pressure. Suction on Pstatic must do the same.
5. Shine a strong lamp on the board. The pressure must not change: the block must keep light out.

## Checked, and not checked

| Check | Result |
|---|---|
| Electrical rules (ERC), all levels | 0 findings |
| Design rules (DRC), board against schematic | 0 findings, 0 unconnected |
| Block and nipples against board and parts in 3D | No overlap except thread in thread. 0.5 mm between the collars of the nipples |
| Machinability of the block (SolidCraft) | No issues except the engraved text, which needs an engraving tool |
| Walls of the block | 2.1 mm at the G1/8 threads, by calculation; JLCCNC advises 1.5 mm for plastic |
| Fit of a real hose on the nipple | **Not tested** |
| Tightness, noise, light, temperature, vibration | **Not tested** |
| Part rotation at JLCPCB | **Not checked**: see the preview |

## Sources

- Hose size: [Winter instrument tubing, 5 mm inside, 1.5 mm wall](https://www.cumulus-soaring.com/store/winter-tubing-connectors-and-miscellaneous). Names of the ports: LXNAV manuals
- G1/8 thread: ISO 228-1
- Bosch BST-BMP581-DS004-13: pins (table 28), land pattern (figure 32), 10 Ω in the supply (6.2.5), soldering (8.4)
- Honeywell HSC data sheet 50099148: pins (table 11), pad layout (figure 9), port direction, error band
- [JLCCNC design guideline](https://jlccnc.com/help/article/CNC-Machining-Design-Guideline) and
  [thread guideline](https://jlccnc.com/help/article/Threaded-Hole-Guideline)
- The idea of two absolute sensors and one differential sensor on one board is also used by [OpenVario](https://openvario.de).
  This is an own design: no schematic, layout or code was copied.

# Air data board and pressure block

Measures the three pressures of a glider: **TE** (total energy, for the variometer), **Ptotal** (pitot) and **Pstatic**.
Each has a barbed nipple for the usual instrument hose, 5 mm inside.
**Never a primary flight reference. Do not connect it to a pitot or static line that a certified or primary instrument uses.**

**Status: board rev C and block rev C, drawn, checked and simulated on the computer. Nothing has been built or measured, and the firmware does not read this board yet.**

![Board and block](assembly.png)

## What it is

| Part | Job | Switch channel | From the data sheet |
|---|---|---|---|
| U2, Bosch BMP581 | Pstatic | 0 | 30–125 kPa, typical noise 0.08 Pa RMS, typical absolute error ±30 Pa |
| U3, Bosch BMP581 | Ptotal | 1 | The same |
| U4, Bosch BMP581 | TE, for the variometer | 2 | The same |
| U5, TI TCA9548A | I2C switch at 0x70 | | The BMP581 has only two addresses. All three use 0x46, each on its own channel |

- JLCPCB fits every part. Nothing is soldered by hand, and there are no hoses on the board.
- 0.08 Pa is about 7 mm of height near sea level. The variometer needs that; the hoses and the TE tube will add more noise.
- **Airspeed is Ptotal minus Pstatic**, worked out in the program. Read both at the same moment. **Zero it before each flight:** two
  sensors can differ by 60 Pa or more.
- After zeroing, the typical values are ±6 Pa and ±0.5 Pa per degree for each sensor. With 20 degrees of temperature change that is
  about 17 Pa by calculation: 2 km/h at 100 km/h, but 19 km/h near standstill. **Not measured.**
- **No TE tube:** connect the TE port to the static hose with a T-piece. The two sensors then check each other.
- The board has its own 3.3 V regulator, and a filter for each sensor. See below.

## Clean supply for the sensors

| Layer | Contents |
|---|---|
| 1 | Parts, signals, ground |
| 2 | Ground, unbroken |
| 3 | 3.3 V under the electronics, ground under the sensors |
| 4 | A few signals, ground |

| Place | Filter |
|---|---|
| 5 V in | C10 100 nF at the connector, ferrite FB1, R13 10 Ω, C1 10 µF. R13 stops the swing when the cable is plugged in |
| 3.3 V | Regulator U1 with C2 1 µF |
| Each sensor | 10 Ω and 1 µF outside the block, then 100 nF and 1 µF beside the sensor, inside its chamber |
| I2C switch U5 | C9 100 nF and C11 1 µF |

Simulated in LTspice with `python cad/airdata/sim/run.py`. Rev B is the earlier board without R13, C10 to C14, and with 4.7 kΩ at
the cable:

| Simulation | Rev B | Rev C | Limit |
|---|---|---|---|
| Highest voltage at U1 when 5 V is plugged in | 6.12 V | 5.21 V | 6 V |
| Noise on 5 V that reaches a sensor, 10 kHz | -66 dB | -82 dB | |
| The same at 100 kHz | -93 dB | -115 dB | |
| Dip in a sensor's supply when it measures | 1.1 mV | 0.7 mV | |
| Rise time of a sensor's supply | 22 µs | 40 µs | At least 10 µs |
| Rise time of SCL and SDA, 1 m cable | 603 ns | 282 ns | 300 ns at 400 kHz |

**These are models, not measurements.** Cable, ferrite and the loss of capacitance under voltage are assumed; each `.cir` file says how.
Not simulated: how U1 regulates in detail, static discharge, noise above 100 kHz, and what the noise does to the pressure.

## Folders

| Path | Contents |
|---|---|
| `pcb/` | KiCad 10 project: schematic, board, own symbols, footprints and 3D models. The 3D view also shows the block and nipples from `block/`. Drawn by the [schematic rules](../SCHEMATIC_RULES.md) |
| `sim/` | LTspice simulations of the supply and the I2C lines |
| `block/` | Block and hose nipple: `.sc` (SolidCraft, the source), STEP file, drawing with the threads |
| `production/` | Files for JLCPCB, schematic as PDF, picture. Made by `python cad/airdata/export.py`: do not edit |

## Order

Prices and stock change. All 35 parts on the list were in stock at JLCPCB on 2026-12-24 or 25.

**1. Board with parts (JLCPCB, PCB assembly)**

1. Upload `production/airdata-gerbers.zip`. **4 layers**, 70 x 38 mm, 1.6 mm, 1 oz outside, stackup JLC04161H-7628. Check that
   the order is L1 `F_Cu`, L2 `In1_Cu`, L3 `In2_Cu`, L4 `B_Cu`. **Surface: ENIG**, because the pads of the
   BMP581 are small and must be flat. **Via covering: plugged**, if offered.
2. Choose assembly of the top side. Upload `airdata-bom.csv` and `airdata-positions.csv`.
3. **Check pin 1 of U1 to U5, D1 and J1 in the preview.** JLCPCB's own models are sometimes turned compared with KiCad's.
   The dot beside U2, U3 and U4 is pin 1. Correct the turn in the preview.
4. Ask for **no board washing** in the remarks: the BMP581 has an open hole and must not get wet.

**2. Block (JLCCNC, CNC machining)**

Upload `block/airdata_block.step` and `block/airdata_block-drawing.pdf`. Material **POM, black**, 1 piece. Say that it has threads:
3 x G1/8 and 6 x M3. Machined POM is chosen instead of 3D printing because it is airtight and holds a thread.

**3. Nipples: buy them, or have them made**

- **Buy:** 3 barbed hose fittings, **G1/8 male, parallel thread, for hose with 5 mm inside** (also sold as 3/16 inch barb).
  Spanner size at most 14 mm, thread at most 8 mm long. Not R1/8 or NPT: a tapered thread can crack the plastic.
- **Or have them made** at JLCCNC, for example together with the block: `block/hose_nipple.step` and `block/hose_nipple-drawing.pdf`,
  aluminium 6061, 3 pieces.

They are not a part of the block: a plastic barb breaks easily, and then the whole block is lost.
**Measure your hose first.** 5 mm inside is typical in gliders. For 6 mm hose: Festo N-1/8-P-6 (3605).

**4. Buy elsewhere**

| Part | Number | Note |
|---|---|---|
| O-ring 8 x 1.5 mm, NBR 70 | 3 | Squeezed 23 % |
| Flat sealing washer 10 x 13.5 x 1 mm, nylon or fibre | 3 | Between nipple and block. Not needed if the nipple has its own seal |
| Screw M3 x 6 | 6 | Through the board, into the block |
| Cable, JST GH 4 pins | 1 | Pin order below |

## Assemble

1. Look at the ring areas around U2, U3 and U4. They must be clean and without scratches. Do not wash the board.
2. Put the three O-rings in the block. Put the block on the board, between the two corner marks. Tighten the six M3 screws
   crosswise, by hand (the threads are plastic).
3. Put a washer on each nipple. Screw them in by hand, then at most a quarter of a turn. Hold the nipple with a spanner when you
   pull a hose off.

Seen from the hose side the nipples are, from left to right: **TE, Ptotal, Pstatic**. The names are engraved on top of the block and
printed under the board.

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
- SDA and SCL are 3.3 V, pulled up on this board with 2.2 kΩ. Do not add more pull-ups. Cable at most 1 m at 400 kHz; use
  100 kHz for a longer one.

## Test before it flies

1. No hoses: 5 V to GND must not be a short circuit. Then 3.3 V over C2, and the switch at 0x70. A sensor must answer at 0x46 on each of
   channels 0, 1 and 2, one channel at a time.
2. U2, U3 and U4 with open ports must agree within about 60 Pa. Note the differences.
3. **Leak test:** T-piece with a syringe on one port at a time. Change the pressure by at most 2 kPa, close, and watch for a minute. If
   the pressure falls, tighten or change the ring. **Never blow with the mouth or with compressed air.**
4. A small pressure on Ptotal must give a positive speed pressure. Suction on Pstatic must do the same.
5. Shine a strong lamp on the board. The pressure must not change: the block must keep light out.

## Checked, and not checked

| Check | Result |
|---|---|
| Electrical rules (ERC), all levels | 0 findings |
| LTspice, supply and I2C | All limits kept, see the table above |
| Design rules (DRC), board against schematic | 0 findings, 0 unconnected |
| Block and nipples against board and parts in 3D | Checked with rev B: no overlap except thread in thread. The new capacitors in the chambers fit by calculation. 1.8 mm between bought nipples with a 14 mm spanner size, by calculation |
| Machinability of the block (SolidCraft) | No issues before the text was added. The text needs an engraving tool. The block was then made 2 mm deeper |
| Walls of the block | 1.5 mm at the M3 threads beside the short ends, by calculation; JLCCNC advises 1.5 mm for plastic |
| Fit of a real hose on the nipple | **Not tested** |
| Tightness, noise, light, temperature, vibration | **Not tested** |
| Part rotation at JLCPCB | **Not checked**: see the preview |

## Sources

- Hose size: [Winter instrument tubing, 5 mm inside, 1.5 mm wall](https://www.cumulus-soaring.com/store/winter-tubing-connectors-and-miscellaneous). Names of the ports: LXNAV manuals
- G1/8 thread: ISO 228-1
- Bosch BST-BMP581-DS004-13: pins (table 28), land pattern (figure 32), 10 Ω in the supply (6.2.5), soldering (8.4)
- [TI LP5907 data sheet](https://www.ti.com/lit/ds/symlink/lp5907.pdf): 6 V limit, capacitors, ripple rejection.
  [ST USBLC6-2 data sheet](https://www.st.com/resource/en/datasheet/usblc6-2.pdf)
- [TI TCA9548A data sheet](https://www.ti.com/lit/ds/symlink/tca9548a.pdf), SCPS207H: pins and the resistor at RESET (table 4-1)
- [JLCCNC design guideline](https://jlccnc.com/help/article/CNC-Machining-Design-Guideline) and
  [thread guideline](https://jlccnc.com/help/article/Threaded-Hole-Guideline)
- This is an own design: no schematic, layout or code was copied.

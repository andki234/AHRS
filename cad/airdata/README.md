# Air data board and pressure block

Measures the three pressures of a glider: **TE** (total energy, for the variometer), **Ptotal** (pitot) and **Pstatic**.
Each has a barbed nipple for the usual instrument hose, 5 mm inside.
**Never a primary flight reference. Do not connect it to a pitot or static line that a certified or primary instrument uses.**

**Status: board and block rev A.02, drawn, checked and simulated on the computer. Nothing has been built or measured, and the firmware does not read this board yet.**

![Board and block](assembly.png)

## What it is

| Part | Job | Switch channel | From the data sheet |
|---|---|---|---|
| U2, Bosch BMP581 | Pstatic | 2 | 30–125 kPa, typical noise 0.08 Pa RMS, typical absolute error ±30 Pa |
| U3, Bosch BMP581 | Ptotal | 1 | The same |
| U4, Bosch BMP581 | TE, for the variometer | 0 | The same |
| U5, TI TCA9548A | I2C switch at 0x70 | | The BMP581 has only two addresses. All three use 0x46, each on its own channel |

- JLCPCB fits every part. Nothing is soldered by hand, and there are no hoses on the board.
- 0.08 Pa is the best setting of the sensor, and only for slow readings. At our setting, 50 readings a second, expect about
  **0.30 Pa**, or 25 mm of height near sea level. The hoses and the TE tube add more.
  See [AIRDATA_SENSOR_SETTINGS.md](../AIRDATA_SENSOR_SETTINGS.md).
- **Airspeed is Ptotal minus Pstatic**, worked out in the program. Read both within 5 ms. **Zero it before each flight:** two
  sensors can differ by 60 Pa or more.
- After zeroing, the typical values are ±6 Pa (at 700 to 1100 hPa and 15 to 55 °C) and ±0.5 Pa per degree for
  each sensor. With 20 degrees of temperature change that is about 17 Pa by calculation: 2 km/h at 100 km/h, but 19 km/h near standstill. **Not measured.**
- **No TE tube:** connect the TE port to the static hose with a T-piece. The two sensors then check each other.
- The board has its own 3.3 V regulator, and a filter for each sensor. See below.

## Clean supply for the sensors

| Layer | Contents |
|---|---|
| 1 | Parts, signals, ground |
| 2 | Ground, unbroken |
| 3 | 3.3 V under the electronics, ground under the sensors |
| 4 | Signals from the sensors, ground |

| Place | Filter |
|---|---|
| 5 V in | C10 100 nF at the surge protector D1, ferrite FB1, R13 10 Ω, C1 10 µF. R13 stops the swing when the cable is plugged in |
| 3.3 V | Regulator U1 with C2 1 µF |
| Each sensor | 10 Ω and 1 µF outside the block, then 100 nF at pin 1, 100 nF at pin 10 and 1 µF, all on one copper area beside the sensor, inside its chamber |
| I2C switch U5 | C9 100 nF and C11 1 µF |

Simulated in LTspice with `python cad/airdata/sim/run.py`. Rev B is the earlier board without R13, C10 to C17, and with 4.7 kΩ at
the cable:

| Simulation | Rev B | Now | Limit |
|---|---|---|---|
| Highest voltage at U1 when 5 V is plugged in | 6.12 V | 5.21 V | 6 V |
| Noise on 5 V that reaches a sensor, 10 kHz | -66 dB | -82 dB | |
| The same at 100 kHz | -93 dB | -116 dB | |
| Dip in a sensor's supply when it measures | 1.1 mV | 0.7 mV | |
| Rise time of a sensor's supply | 22 µs | 42 µs | At least 10 µs |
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

Prices and stock change. All 38 parts on the list were in stock at JLCPCB on 2026-12-24 or 25.

**1. Board with parts (JLCPCB, PCB assembly)**

1. Upload `production/airdata-gerbers.zip`. **4 layers**, 70 x 40 mm, 1.6 mm, 1 oz outside, stackup JLC04161H-7628. Check that
   the order is L1 `F_Cu`, L2 `In1_Cu`, L3 `In2_Cu`, L4 `B_Cu`. **Surface: ENIG**, because the pads of the
   BMP581 are small and must be flat. **Via covering: Epoxy Filled & Capped, all vias.** It costs extra and must be chosen in the
   form: the files do not carry it. 21 vias lead into the pressure chambers, and an open one is a leak.
2. Choose **Standard** assembly of the top side; Economic does not take the BMP581. The board is smaller than the 70 x 70 mm that
   Standard needs, so it must be ordered as a **panel of two, 70 x 96 mm, with routed gaps and tabs, not V-cut**. The panel is not
   drawn yet. See [JLCPCB_ORDERING.md](../JLCPCB_ORDERING.md). Upload `airdata-bom.csv` and `airdata-positions.csv`.
3. **Check pin 1 of U1 to U5, D1 and J1 in the preview.** JLCPCB's own models are sometimes turned compared with KiCad's.
   The dot beside U2, U3 and U4 is pin 1. Correct the turn in the preview.
4. Ask for **no board washing** in the remarks: the BMP581 has an open hole and must not get wet.

**2. Block (JLCCNC, CNC machining)**

**Use the ready prompt for Claude in Chrome: [ORDER_PROMPT.md](block/ORDER_PROMPT.md).** It stops before payment.
**First print a sample of the box wall and measure it:** see [MECHANICS.md](../MECHANICS.md), "Interface to the box".
Block rev A.02, `block/airdata_block.step` with `block/airdata_block-drawing.pdf`: **aluminium 6061, black anodised, no bead blasting**,
1 piece, threads 3 x G1/8 and 10 x M3. Metal holds the threads, does not creep and is airtight. The prompt also asks for prices of
untreated aluminium and POM plastic. The block does not fit older boards. Design: [MECHANICS.md](../MECHANICS.md); in Word, still rev A.01: [MECHANICAL_DESIGN.docx](block/MECHANICAL_DESIGN.docx).

**3. Nipples: buy them, or have them made**

- **Buy:** (none found for sale for 5 mm hose so far) 3 barbed hose fittings, **G1/8 male, parallel thread, for hose with 5 mm inside** (also sold as 3/16 inch barb).
  Spanner size at most 14 mm. **Thread at most 7.5 mm long with the 1 mm washer, 6.5 mm if the nipple has its own seal:** a longer
  one bottoms before it seals. Tighten with a deep socket, there is no room for an open spanner.
  Not R1/8 or NPT: a tapered thread can split the port or leak.
- **Or have them made** at JLCCNC, for example together with the block: `block/hose_nipple.step` and `block/hose_nipple-drawing.pdf`,
  aluminium 6061, 3 pieces.

They are not a part of the block: a damaged barb can then be replaced alone.
**Measure your hose first.** 5 mm inside, 8 mm outside is usual in gliders, and 3/16 inch fits too. 6 mm and 1/4 inch do **not** fit
our nipple. See [AVIONICS.md](../AVIONICS.md). For 6 mm hose: Festo N-1/8-P-6 (3605).

**4. Buy elsewhere**

| Part | Number | Note |
|---|---|---|
| O-ring 8 x 1.5 mm, NBR 70 | 3 | Squeezed 23 % |
| Flat sealing washer 10 x 13.5 x 1 mm, nylon or fibre | 3 | Between nipple and block. Not needed if the nipple has its own seal |
| Screw M3 x 8, head **5.5 mm** wide, at most 6 mm, low pan or button head, **stainless A4: not magnetic**, not painted | 6 | From under the board, into the block. No washer. They also connect the block to GND |
| Screw M3 x 10, **hex socket cap head, stainless A4**, and washer Ø9 x 0.8 | 4 | From outside through the wall of the box into the block. Another head than the M3 x 8: a long screw in a board hole jams, and the O-rings do not seal |
| Thread grease | A little | On the threads of the nipples |
| Cable, JST GH 4 pins | 1 | Pin order below |

## Assemble

1. Look at the ring areas around U2, U3 and U4. They must be clean and without scratches. Do not wash the board.
   Lay a steel ruler on the bare board. It may bow at most 0.15 mm along and 0.05 mm across (our own limit). Above 0.35 mm along: use another board.
2. Lay the block upside down and put the three O-rings in it. Lay the board on top, parts down, so that the rings cannot fall out.
   **The names engraved on the block must be at the same ends as `Pstatic` and `TE` on the board, and the nipples must point the way
   the arrows at `HOSES` point.** If the two middle screws do not meet their holes, the block is turned.
   Put in all six M3 x 8 screws by hand. Tighten crosswise in two rounds: 0.2 Nm, then 0.4 Nm.
   **The six screws ground the block:** measure at most 1 ohm from a screw head, and from the bare thread of a port, to GND at J1. The black
   surface is anodised and does not conduct. **The block and metal nipples must not touch the airframe:** that would be a second ground.
3. Fit the nipples before the board if you can: a washer on each, a thin film of grease on the thread, none in the bore. About 3 Nm. Hold the nipple with a spanner when you
   pull a hose off.

Seen from the hose side, from left to right:

| Mounted with | Order |
|---|---|
| The board above the block (advised) | **Pstatic, Ptotal, TE**, the same as LXNAV S8x and S10x |
| The block above the board | **TE, Ptotal, Pstatic**, the reverse |

Go by the names, never by the place: with TE and Pstatic exchanged the values still look believable. The names are
engraved on the front of the block and printed under the board.

**Mount it with the nipples pointing down, and never flat with the block on top of the board:** water runs down to the sensors, and
they must stay dry. A water trap in each hose helps. **The block is screwed to the box and carries the board.** The board has no screws of its
own to the box. Leave 5 mm free under the board for the screw heads. Dimensions and rules: [MECHANICS.md](../MECHANICS.md).

## Connect

| J1 | Signal | To the ESP32-S3 DevKit |
|---|---|---|
| 1 | 5 V | 5V |
| 2 | SCL | A free pin, suggestion GPIO5 |
| 3 | SDA | A free pin, suggestion GPIO4 |
| 4 | GND | GND |

- Use the second I2C bus of the ESP32-S3, not the bus of the IMU: a fault here must never stop the attitude.
- SDA and SCL are 3.3 V, pulled up on this board with 2.2 kΩ. Do not add more pull-ups. Cable at most 1 m. Start at
  200 kHz. 100 kHz is the lowest clock that the BMP581 allows.
- **The DevKit end of the cable has no key.** Mark the wires and measure 5 V and GND in the plug before it is connected.
- **A short circuit in this cable can stop the ESP32-S3, and with it the attitude.** The 5 V must be current-limited at the DevKit
  before it flies. That small carrier board is not designed yet. See [INTERFACES.md](../INTERFACES.md).

## Test before it flies

1. No hoses: 5 V to GND must not be a short circuit. Then 3.3 V over C2, and the switch at 0x70. A sensor must answer at 0x46 on each of
   channels 0, 1 and 2, one channel at a time.
2. U2, U3 and U4 with open ports must agree within about 60 Pa. Note the differences.
3. **Port and leak test, after every assembly:** T-piece with a syringe on one port at a time. Pull a little suction, at most 2 kPa.
   **Only the sensor with the same name may change.** If TE and Pstatic have changed places, the hoses are exchanged. Then close and watch
   for a minute. If the pressure moves back by more than 20 Pa (our own limit), tighten or change the ring.
   Do it once with suction and once with pressure: 1 °C changes a closed hose by about 350 Pa, and half the difference is the leak.
   **Never blow with the mouth or with compressed air.**
4. A small pressure on Ptotal must give a positive speed pressure. Suction on Pstatic must do the same.
5. Shine a strong lamp on the board. The pressure must not change: the block must keep light out.

## Checked, and not checked

| Check | Result |
|---|---|
| Electrical rules (ERC), all levels | 0 findings |
| LTspice, supply and I2C | All limits kept, see the table above |
| Design rules (DRC), board against schematic | 0 findings, 0 unconnected |
| Block and nipples against board and parts in 3D | Rev A.02 with a 3.7 to 4.3 mm wall: no overlap except thread in thread, 0.77 mm from the nearest capacitor to the block. 1.8 mm between bought nipples with a 14 mm spanner size, by calculation |
| Machinability of the block (SolidCraft) | No finding on the body. All findings are in the engraved text, which needs an engraving tool |
| Walls of the block | 1.5 mm at the M3 threads beside the short ends, by calculation |
| Error budget and limits for the bench tests | Calculated: [MEASUREMENT_REVIEW.md](../MEASUREMENT_REVIEW.md) |
| Fit of a real hose on the nipple | **Not tested** |
| Tightness, also of the filled vias, noise, light, temperature, vibration | **Not tested** |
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

<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Hardware design record: air data board and pressure block, both rev A.02

2026-12-25. What the hardware team used and decided, in one place, for whoever changes the board later.
**Nothing is built or measured.** Pin connections are exported from the schematic; the rest is from the team's documents.
If this file and the [schematic](airdata/pcb/airdata.kicad_sch) differ, the schematic is right.

In depth, with calculations and pictures: [HARDWARE_DESIGN.docx](HARDWARE_DESIGN.docx). The block:
[MECHANICAL_DESIGN.docx](airdata/block/MECHANICAL_DESIGN.docx).

**Rev A.02 is the first version meant to be made.** It is A.01 with a larger board without H1 to H4, and a block that is screwed to the wall of
a box. The drafts were called board rev B and C, block rev B, C and D. The circuit is the same
as in board rev C, with three more capacitors: C15, C16 and C17. The block needs the board of the same revision: older boards do not fit.
Where the work stands: [team/HANDOVER.md](team/HANDOVER.md). Decisions: [team/STATUS.md](team/STATUS.md).

## 1. How it works

```
J1 5 V -> C10, D1 -> FB1 -> R13 10 ohm -> C1 -> U1 3.3 V -> C2 -> layer 3 -+-> U5 with C9, C11
                                                                           +-> 10 ohm + 1 uF -> each sensor (2 x 100 nF + 1 uF)
J1 SCL, SDA -> D1 -> R1, R2 -> U5 at 0x70 -+- channel 0 -> U4, TE
                                           +- channel 1 -> U3, Ptotal
                                           +- channel 2 -> U2, Pstatic
```

Greatest current 5.3 mA by calculation. Limit it to 150 mA at the DevKit.

## 2. Pinouts

### J1, cable: JST GH, 4 pins, SM04B-GHS-TB. The order is fixed

| Pin | Net | ESP32-S3 DevKit |
|---|---|---|
| 1 | +5V_IN | 5V, through a current limit |
| 2 | SCL | GPIO5, 100 Ω in series (planned) |
| 3 | SDA | GPIO4, 100 Ω in series (planned) |
| 4 | GND | GND |
| Tabs | GND | |

GPIO6 is planned as switch for the 5 V and GPIO7 for its fault signal. All ESP32-S3 pins: [INTERFACES.md](INTERFACES.md), section 4.

### U2 (Pstatic), U3 (Ptotal), U4 (TE): Bosch BMP581, LGA-10

`x` = STATIC, TOTAL or TE. All three answer at 0x46.

| Pin | Name | Net | Why |
|---|---|---|---|
| 1 | VDDIO | Vx | Same filtered supply as VDD |
| 2 | SCK/SCL | SCL_x | |
| 3 | VSS | GND | |
| 4 | SDI/SDA | SDA_x | |
| 5 | SDO/ADDR | GND | Address 0x46 |
| 6 | CSB | Vx | High chooses I2C |
| 7 | INT | GND | Not used. **The firmware must keep `int_en` at 0** |
| 8, 9 | VSS | GND | |
| 10 | VDD | Vx | |

### U5: TI TCA9548APWR, I2C switch, TSSOP-24

| Pin | Name | Net |
|---|---|---|
| 1, 2, 21 | A0, A1, A2 | GND: address 0x70 |
| 3 | RESET, active low | RESET, only pulled up by R12. Not on J1 |
| 4, 5 | SD0, SC0 | SDA_TE, SCL_TE |
| 6, 7 | SD1, SC1 | SDA_TOTAL, SCL_TOTAL |
| 8, 9 | SD2, SC2 | SDA_STATIC, SCL_STATIC |
| 10, 11, 13 to 20 | SD3 to SD7, SC3 to SC7 | Open. Never switch these channels on |
| 12 | GND | GND |
| 22, 23 | SCL, SDA | SCL, SDA from J1 |
| 24 | VCC | +3V3 |

### U1: TI LP5907MFX-3.3, regulator, SOT-23-5

| Pin | Name | Net |
|---|---|---|
| 1 | IN | V5F, after the filter. At most 6 V |
| 2 | GND | GND |
| 3 | EN | V5F: always on |
| 4 | NC | Open |
| 5 | OUT | +3V3 |

### D1: ST USBLC6-2SC6, protection against static discharge, SOT-23-6

| Pin | Net |
|---|---|
| 1, 6 | SCL, through the part |
| 3, 4 | SDA, through the part |
| 2 | GND |
| 5 | +5V_IN |

## 3. Supply nets

| Net | From | To |
|---|---|---|
| +5V_IN | J1 | C10, D1, FB1 |
| V5D | FB1 | R13 |
| V5F | R13 | C1, U1 |
| +3V3 | U1 | C2, U5, all pull-ups, R3 to R5 |
| VSTATIC, VTOTAL, VTE | R3, R4, R5 | One sensor each |
| GND | J1 | Everything |

## 4. Parts, and why they have these values

| Part | Value | LCSC | Why |
|---|---|---|---|
| R1, R2 | 2.2 kΩ | C25879 | Pull-ups for the cable: 282 ns rise with 1 m (simulated), limit 300 ns at 400 kHz |
| R6 to R11 | 4.7 kΩ | C25900 | Pull-ups for each channel, short lines |
| R12 | 4.7 kΩ | C25900 | Holds RESET of U5 high |
| R3, R4, R5 | 10 Ω, 0402 | C25077 | Filter for each sensor, and a supply that rises slower than 10 µs (Bosch) |
| R13 | 10 Ω, 1206, 0.75 W, pulse proof | C511457 | Damps the swing when the cable is plugged in: 5.21 V at U1 instead of 6.12, limit 6. Peak 5.2 W (simulated). **Do not replace it with an ordinary resistor** |
| FB1 | 600 Ω at 100 MHz | C85833 | Stops radio noise on the 5 V |
| C1 | 10 µF, 0805 | C15850 | Input of U1, and the filter with R13 |
| C2 | 1 µF, 0603 | C15849 | Output of U1. All capacitors on 3.3 V: 8.7 µF, U1 allows 0.7 to 10. **Add no large ones** |
| C3, C5, C7 | 1 µF, 0603 | C15849 | Sensor filter, outside the block |
| C4, C6, C8 | 100 nF, 0402 | C1525 | At pin 10, VDD, of each sensor, inside the chamber |
| C15, C16, C17 | 100 nF, 0402 | C1525 | At pin 1, VDDIO, of each sensor. Bosch draws one capacitor at each supply pin |
| C12, C13, C14 | 1 µF, 0402 | C52923 | Feeds a measurement, inside the chamber |
| C9, C11 | 100 nF, 1 µF, 0402 | C1525, C52923 | At U5 |
| C10 | 100 nF, 0402 | C1525 | At pin 5 of D1, as ST draws it |
| U1 | LP5907MFX-3.3 | C80670 | Low noise |
| U2, U3, U4 | BMP581 | C5362283 | JLCPCB fits it, 0.30 Pa noise at our setting. JLCPCB: Standard assembly only |
| U5 | TCA9548APWR | C130026 | The BMP581 has only two addresses, and we need three sensors |
| D1 | USBLC6-2SC6 | C7519 | Static discharge from the cable |
| J1 | SM04B-GHS-TB | C189895 | Small connector that locks |

Possible spares, not decided: TPS7A2033 for U1, PCA9548A for U5. Check pins and code in the data sheets first.

## 5. Board

| Subject | Choice |
|---|---|
| Size | 70 x 40 mm, 1.6 mm thick, corners rounded, all parts on top |
| Stackup | JLC04161H-7628, 4 layers, 1 oz outside |
| Layer 1 | Parts and signals. 0.21 mm above the ground of layer 2 |
| Layer 2 | Ground, unbroken. **Never put a track here** |
| Layer 3 | 3.3 V under the electronics, ground under the sensors. Border at y 85.0 |
| Layer 4 | Ground and 118 mm of tracks. The sensor lines pass under the O-rings here |
| Tracks | Signals 0.2 mm, sensor supply 0.25 to 0.3, 5 V at least 0.5 except close to a pad |
| Gap to ground areas | 0.20 mm |
| Vias | 168, hole 0.3, diameter 0.6 mm. **All filled with epoxy, capped with copper** and covered by solder mask |
| Sensor supply | One solid copper area on layer 1 joins pin 1, pin 10, both 100 nF and the 1 µF |
| Ground for the block | Bare copper rings, 6.4 mm, on the back at H5 to H10. The screws carry it to the block. |
| Text | At least 1.0 mm high, 0.15 mm line, 0.15 mm from pads |

Main positions in KiCad, mm: U2 (82, 71), U3 (100, 71), U4 (118, 71), U5 (98.5, 91.5), U1 (109.8, 94), J1 (122.5, 94.75).

**Never change without the block's drawing:**

- positions of U2 to U4 and the holes H5 to H10
- the chambers: parts inside radius 3.2 mm, at most 2.65 mm high
- the O-ring seats, radius 3.5 to 5.55 mm: unbroken ground on layer 1 under the solder mask. No track,
  gap, pad, via, mask opening or print
- vias in a chamber: seven, centres within 3.15 mm of the sensor's centre, all filled. None between there and 6.25 mm
- under the block: parts only inside the chambers, only ground on layer 1, other copper at least 0.7 mm from the block's outline

Holes: the block carries the board, so there are no mounting holes (H1 to H4 are removed). H5 to H10 3.4 mm for the block, at (76, 63), (124, 63),
(76, 79), (124, 79), (91, 68), (109, 68).

## 6. Pressure block and hoses

| Subject | Value |
|---|---|
| Block | 54 x 30.2 x 23 mm, 74 wide at the flanges, aluminium 6061-T6, black anodised, 100 g |
| Box | Nose 4.2 through a 4 mm wall, four M3 x 10 into the flanges. [MECHANICS.md](MECHANICS.md), "Interface to the box" |
| Chambers | Three, radius 3.5 mm, 18 mm apart |
| O-rings | 8 x 1.5 mm, NBR 70, squeezed 23 % |
| Ports | G1/8, 14 mm above the board |
| Screws | Six M3 x 8 from under the board, head 5.5 mm advised, at most 6, 0.4 Nm. Stainless A4, not magnetic. They ground the block, at most 1 ohm |
| Nipple | Own design, three barbs Ø6.2, for hose 5 mm inside. 6 mm hose does not fit |

**The block fits one way only:** H9 and H10 are both on the hose side, so a turned block misses them by 6 mm. Still test one port at
a time: hoses can be exchanged. The bottom of the block must be flat within 0.03 mm, 0.05 can be accepted.

## 7. Limits and weak points

| Limit | Value |
|---|---|
| I2C clock | Start at 200 kHz. U5 allows at most 400, BMP581 at least 100 |
| Open channels | One at a time: three draw 3.2 mA when low, U5 is specified for 3 |
| Pull-ups in the ESP32-S3 | Off on GPIO4 and GPIO5 |
| Cable | At most 1 m. The rise time has only 18 ns to spare at 400 kHz |
| Supply at J1 | 5 V from USB, never reversed. U1 is destroyed above 6 V |

- **A short circuit in the 5 V cable stops the ESP32-S3, and with it the attitude.** Cured by the carrier board, which is not designed.
- **A shorted channel can lock U5**, and only switching off the 5 V frees it. The attitude is not affected.
- **One badly filled via in a chamber is a leak that no O-ring can stop:** about 0.8 km/h by calculation. Order "Epoxy Filled & Capped"
  and test every board. JLCPCB does not promise that a filled via is airtight.
- The cable has no key at the DevKit end: measure before plugging in.
- There are no test points. Measure at C2 (3.3 V), C10 (5 V) and R12 (RESET).

**U3 (Ptotal) stands exactly where the diagonals between the outer block screws cross**, at (100, 71). Bosch advises against that point
(handling instructions, p. 16), because a bent board stresses the sensor most there. A calculation shows that the O-rings bend the board
more than the crossing does. H9 and H10 were therefore moved in rev A.01: about 26 % less strain at U3, 264 against 359 microstrain.
What that does to the pressure is not known; a rough estimate is 8 Pa. Log all three sensors before and after the screws are
tightened, then over temperature. Limits: [MEASUREMENT_REVIEW.md](MEASUREMENT_REVIEW.md).

### Checked against general advice on capacitors, 2026-12-25

Compared with [Sierra Circuits' guidelines][sierra] after the layout was finished. Distances are measured in the board file,
the rest is calculated with assumed values.

| Advice | Here | Verdict |
|---|---|---|
| Capacitor close to the pin, supply through it first | Edge to edge: 100 nF is 0.67 mm from VDD and from VDDIO of each sensor, 0.92 mm from VCC of U5 | Good |
| Ground via beside the capacitor | Centre to centre at the sensors: 0.94 and 0.97 mm from the 100 nF, 1.10 mm from the 1 µF | Good, better than the draft's 4.25 mm |
| Capacitors of equal value | 1 µF and 100 nF are mixed. Resonance at most 1.5 Ω near 10 MHz | Accepted: a sensor takes 0.26 mA |
| Bulk capacitor of 10 µF or more | On 5 V only. The regulator allows at most 10 µF on 3.3 V | Follows the data sheet |

[sierra]: https://www.protoexpress.com/blog/decoupling-capacitor-placement-guidelines-pcb-design/

## 8. Decided, and what was rejected

| Decision | Instead of | Reason |
|---|---|---|
| Three absolute sensors | One differential sensor, Honeywell HSC | Not in JLCPCB's stock, hoses on the board, ±138 Pa error |
| I2C switch | SPI, or a microcontroller on the board | 4 wires instead of 8, no extra program |
| TE on channel 0, Pstatic on 2 | The opposite | The lines do not cross: no vias |
| Recovery by switching the 5 V at the DevKit | RESET as pin 5 in J1 | Also frees a hung sensor and limits a short circuit |
| 4 layers | 2 layers | An unbroken ground under the sensors |
| Vias in the chambers, all filled and capped | Tracks on layer 1 under the O-rings | The rings seal on flat ground copper without 35 µm steps |
| 100 nF at pin 1 and at pin 10 | One 100 nF for both | Bosch draws one at each. The first layout had none at pin 1, and the customer rejected it |
| Block grounded by its screws | A floating block | A charge from the hoses could spark to the parts |
| Block of aluminium 6061 | POM plastic | Metal threads, no creep, half the strain, moves with the board in cold |
| H9 and H10 on the same side | A pattern that also fits turned | Fits one way only, less strain at U3 |

## 9. Next time the board is changed

1. Consider test points.
2. U1, C1, R13 and FB1 have their names in a row below them, a little to the left.
3. The customer wants the **board under the block** (STATUS row 16). Block, drawing and documents must follow before an order.
4. Follow [SCHEMATIC_RULES.md](SCHEMATIC_RULES.md). Run `cad/airdata/export.py` and `cad/airdata/sim/run.py`. Keep only text rules in
   `airdata.kicad_dru`: a copper gap there replaces the 0.20 mm, and the design check does not notice. Then `cad/check.py`.

### Rules for any new layout, also the carrier board

Gates, no exceptions:

- ERC, DRC with parity and unconnected: 0 findings, all severities. No rule relaxed, no finding excluded.
- Use is known first: mounted where, which way up, how assembled. The maker's limits (assembly, edges, spacing) are listed before placement.
- Schematic before board. Every supply pin compared with its data sheet, before the schematic is frozen **and again from the board file of every
  version**, by somebody who did not draw it: pin, capacitors that the data sheet draws, capacitors on the board, distance, copper width, way to
  ground. Something "recommended" is left out only with the customer's yes.
- One unbroken ground plane: no tracks, no split, no via clearances that join into a slot.
- Screw heads, rings and washers stay whole on the board. Fit with block, screws, plug and cable is checked in 3D.
- Pictures of the top and of every layer are looked at. "0 errors" is not the same as a good layout.

Targets, our own numbers. A stricter data sheet wins, and a missed target needs a reason:

| Subject | Target |
|---|---|
| Supply order | Connector, ESD part, filter, regulator, load. One line, no bypass |
| ESD part | Signals pass through its pads, no stubs. Own ground via beside it |
| Regulator | Capacitors within 2 mm of its pins, edge to edge. Short, wide ground |
| Decoupling | Supply reaches the capacitor before the pin, the smallest nearest. Ground via within 1 mm |
| Return paths | Signals run over unbroken ground, not across a split. At most 2 vias per net, a ground via within 1.5 mm of each |
| Sensors | Equal filters and equal copper. Tracks leave symmetrically, none under the sensor. Heat and noise far away |
| Making | Signals 0.2 mm, sensor supply 0.25 to 0.3, 5 V at least 0.5. Vias 0.6/0.3. Thermal relief on ground pads |
| Look | Parts in rows on a 0.5 mm grid, only 0, 45 and 90 degrees. Text one size, at most two directions, not on pads. Pin 1 marked |

## 10. More detail

| Subject | Document |
|---|---|
| Review, calculations, what to measure on the first board | [ELECTRONICS_REVIEW.md](ELECTRONICS_REVIEW.md) |
| ESP32-S3 pins, addresses, cables, faults | [INTERFACES.md](INTERFACES.md) |
| Data sheet rules for each part, with pages | [documents/LAYOUT_REQUIREMENTS.md](documents/LAYOUT_REQUIREMENTS.md) |
| Data sheets with addresses and checksums | [documents/README.md](documents/README.md) |
| Dimensions, tolerances, seals | [MECHANICS.md](MECHANICS.md) |
| Error budget, bench tests, hose resonance | [MEASUREMENT_REVIEW.md](MEASUREMENT_REVIEW.md) |
| Ordering the block | [airdata/block/ORDER_PROMPT.md](airdata/block/ORDER_PROMPT.md) |
| Hoses and installation | [AVIONICS.md](AVIONICS.md) |
| Sensor settings and noise | [AIRDATA_SENSOR_SETTINGS.md](AIRDATA_SENSOR_SETTINGS.md) |
| JLCPCB limits, assembly, panel | [JLCPCB_ORDERING.md](JLCPCB_ORDERING.md) |
| Accepted deviations in the layout | [team/STATUS.md](team/STATUS.md) |

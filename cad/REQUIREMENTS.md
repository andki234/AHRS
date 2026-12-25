<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Requirements: air data board, block and software

First review of the whole system, 2026-12-25, of rev A.01; states updated for rev A.02. Checked again by a `reviewer` at each gate.
**Nothing is built or measured.** "Checked in files" means read from the board, block or order files by me today.

## 1. Verdict

**Rev A.02 is ready on paper, except R33:** larger board, and a block that is screwed to the wall of a box (R32). M1 to M3 are done: the sensor areas are drawn
again, hardware-reviewer has compared every supply pin with its data sheet, and the order files are new. States updated by the main session
after that, 2026-12-25. Sections 3 and 4 describe the first layout and are kept as the reason for the rules.

| Before | Must be ready |
|---|---|
| The order | JLCPCB asked about 0402 beside the BMP581 (0.65 mm). Panel drawn (R27). Hose measured, before the nipples are made. Port order (STATUS 16) |
| First bench test | One test list (S3). 5 V with a current limit, or 47 Ω 1 W in the wire. Marked cable. Leak test |
| Use with the AHRS | Software reviewed and tested (R20 to R22). Carrier board (M4). Every fault tried |
| Flight | Supply (STATUS 12), aircraft and approval (STATUS 17), errors measured, car test, customer's yes |

## 2. Requirements

State: **met on paper** = the design does it, proof is a file check or a calculation. **Open** = proof or work is missing. **Not met** = a
fault.
Sources: C = the customer: [STATUS.md](team/STATUS.md), and the older words in `git show eb81678:cad/TEAM_PROMPT.md`. S = [STATUS.md](team/STATUS.md) with number, P = project rules in CLAUDE.md,
DS and HS = Bosch data sheet and handling instructions, O = our own.

| No. | Requirement | Source | How the design meets it | Proof | State |
|---|---|---|---|---|---|
| R1 | Pstatic, Ptotal and TE, three ports alike | O | Three BMP581, equal chambers and nipples | Checked in files | Met on paper |
| R2 | Nipples fit glider hose | C | 5 mm inside, barbs Ø6.2. Not 6 mm | Calculated, no hose tried | Open: hose not measured, S 17 |
| R3 | Works without a TE tube | O | T-piece to static | Believed | Open: S 9 |
| R4 | Airspeed good enough to use | O | 17 Pa after zero and 20 °C change: 2.2 km/h at 80 | Calculated, typical | Open: no limit set, Q1 |
| R5 | Noise at most 1 Pa a sample | O | 0.30 Pa at 8x | Data sheet | Met on paper |
| R6 | Pstatic to Ptotal at most 5 ms | O | 3.6 ms, plus hoses | Calculated | Met on paper |
| R7 | Decoupling and supply filters in place | C | 10 Ω, 1 µF, 1 µF, 2 x 100 nF a sensor | Simulated | Met on paper |
| R8 | U1 below 6 V when plugged in | DS LP5907 | R13: 5.21 V | Simulated | Met on paper |
| R9 | 100 nF at VDD **and** at VDDIO | DS fig. 26, 28 | One at each pin, 0.67 mm away, on one copper area with 1 µF | Checked in files | Met on paper |
| R10 | Layout follows the data sheets of all parts | C, today | Every supply pin compared, gate 8 | Checked in files by hardware-reviewer | Met on paper |
| R11 | Schematic and board agree, no errors | O | ERC, DRC, parity, unconnected: 0, 0, 0, 0 | Run again today on a copy | Met on paper |
| R12 | Three sensors on one bus, 100 to 400 kHz | DS | Switch at 0x70, one channel at a time, 200 kHz | Calculated | Met on paper |
| R13 | I2C edges below 300 ns with 1 m cable | I2C limit | 282 ns | Simulated, cable assumed | Open: only 18 ns left, measure |
| R14 | 4 layers, all parts fitted on top by JLCPCB | C | 38 parts, 14 types, 70 x 40 mm | Checked in files | Met on paper |
| R15 | Flat, unbroken ground under the O-rings | C | No track or via on L1 there | Checked in files | Met on paper |
| R16 | Airtight chambers | C | 23 % ring squeeze, 21 filled vias | Calculated; filling believed | Open: leak test |
| R17 | Block of 6061, black, fits one way only | C | Holes meet H5 to H10; turned, two miss by 6 mm | Checked in files | Met on paper |
| R18 | Sensors not stressed by the board | HS p14, p16 | H9, H10 moved: 264 microstrain at U3 | Calculated. Bow limit for the bare board: 0.15 mm along, 0.05 across | Open: test A, B |
| R19 | No light, no water on the sensors | HS p10, p11 | Black block, bends, nipples down, traps | Believed | Open: lamp test |
| R20 | Without a board, the software works as before | C | Search in its own task | None. Old firmware not measured | Open |
| R21 | An air data fault never stops the attitude | C | Own bus, task, core | **A 5 V short stops the S3** | **Not met**, M4 |
| R22 | Old or doubtful values never shown as valid | P | Limits 100 and 200 ms, checks | None. 12 corrections missing in the code | Open |
| R23 | Airspeed not into the attitude filter without a yes | C | Shown and recorded only | `nav_core` has no change in git | Met on paper |
| R24 | S3 pins not damaged by the cable | DS S3 | 100 Ω at the DevKit end, planned | Calculated | Open: carrier board |
| R25 | Metric units | C | Documents: yes. Screens: planned | Read | Open: PC and Android screens |
| R26 | Order files come from the reviewed board | O | Exported from rev A.02, 168 + 6 holes | Checked in files | Met |
| R27 | JLCPCB can make and fit it | C | Limits kept, Standard assembly | Read on the web | Open: panel, preview |
| R28 | JLCCNC can make the block | O | 6061, order prompt | Believed: flatness, masking not published | Open: quote |
| R29 | Cost known before the order | O | 154 to 260 USD for 4 boards | Partly assumed | Open: S5 |
| R30 | Never a primary reference, not on certified lines | P | On board, drawings, documents | Read | Met on paper |
| R31 | Documents agree with the files | C | See section 3 | Read | Open: the rows on software and price |
| R32 | Fits in a 3D printed box: nose through the wall, shoulder inside, screwed to the wall, no ground ring cut | C | Rev A.02, "Interface to the box" in [MECHANICS.md](MECHANICS.md) | Calculated, checked in 3D | Met on paper. Open: sample of the wall; the box needs ribs round the flanges |
| R33 | Board under the block. Names upright, water kept from the sensors that way | C, S 16 | The 3D print follows. Block, drawing and documents do not | Read | **Not met** |

## 3. What falls between the roles

**Why the supply routing passed every review**

- The requirement was known: jlcpcb-expert posted "100 nF at VDDIO (pin 1) and 100 nF at VDD (pin 10)" before the layout, and it stands in
  [LAYOUT_REQUIREMENTS.md](documents/LAYOUT_REQUIREMENTS.md). There it is "recommended", and our own judgement below it replaced it with
one
  100 nF and 1 µF. The reason was that both pins share a supply. Nobody asked for a yes to that deviation.
- The schematic was frozen without comparing the capacitors with Bosch's figures. ELECTRONICS_REVIEW.md checks the BMP581's pins, not
  these.
  After the freeze, "do not change parts" stopped the layout from curing it.
- Later reviews compared each version with the one before. "Equal to rev C" repeats rev C's faults.
- DRC, ERC and `metrics.py` do not know Bosch's figures. The metric "100 nF is 1.5 mm from VDD" is true, and says nothing about pin 1.
- **My accuracy review also said yes.** It named the supply as unknown, but did not look at the capacitors. That was a gap.

**The gate that should have caught it is gate 6** (each requirement on the librarian's list met, or reported with a reason). For final2 it
was
"as final1, not checked again". For rev A.01 no result is written. The cure is now a rule in [HARDWARE_DESIGN.md](HARDWARE_DESIGN.md), section 9:

1. In phase 2, before the freeze: each supply pin against the data sheet's figure: capacitor, value, series resistor. Deviations go to the
   customer.
2. In phase 5: the same table from the board file, for **each pin**: length and width from capacitor to pin, way back to ground, vias.
3. Gate 6 is done again for every version, by someone who did not draw it, with pictures beside the data sheet's figures.

**What the first layout had** (measured in the board file at U3; U2 and U4 are made as copies)

| Path | First layout |
|---|---|
| 100 nF to pin 10 (VDD) | 1.5 mm, centres. Good |
| 100 nF to pin 1 (VDDIO) | 2.7 mm of track, 0.2 mm wide. No own capacitor |
| Pin 6 (CSB) | 8.8 mm on L4 round the sensor. Harmless: it only selects I2C |
| 1 µF outside to 1 µF inside | About 17 mm, 0.25 to 0.3 mm wide, two vias. No plane |

My judgement: at 0.26 mA the electrical effect is probably small (0.7 mV dip, simulated for the draft). But Bosch gives no figure for
supply
disturbance, so nobody can show that it is harmless. A supply area for each filtered net, instead of a thin track, is worth trying.
Extra parts must stay inside radius 3.2 mm and below 2.65 mm, or the block changes.

**Contradictions still open.** The others from the first review are corrected.

| Where | Says | Against |
|---|---|---|
| HARDWARE_DESIGN.docx, MECHANICAL_DESIGN.docx | Rev C, and rev A.01 | Files are A.02 |
| JLCPCB_ORDERING.md, price | 154 to 260 USD | **No row for filled and capped vias** |
| INTERFACES.md section 7 | About 8 mA | 5.3 mA in HARDWARE_DESIGN.md and ELECTRONICS_REVIEW.md |
| Block, drawing and the documents listed in [STATUS.md](team/STATUS.md), row 16 | Board above the block | The customer: board under the block |

**Nobody owns:** the carrier board (no design, waits for S 7), the cable, the one test list, the panel, a limit for accuracy, the flatness
of
the **bare board**, and the approval to fit the unit in the aircraft.

## 4. Technical questions without an answer in writing

Answered since the first review: fit of the block, the comparison with every data sheet, the capacitors, the grounding of the block.

- Price of filled vias? Bow of the bare board, and can 0.5 % or less be promised?
- May it be fitted in this aircraft? "Not clear": needs the aircraft and a technician.

## 5. Questions to the customer

All of them are in [STATUS.md](team/STATUS.md), the only list. Before an order: 3, 5, 16, 26 and the hose in 17. Before flight: 6, 9, 12 and 17.

## 6. Findings

| No. | Level | Finding | Owner |
|---|---|---|---|
| M1 | **Done** | 100 nF at pins 1 and 10, supply paths drawn again, customer's yes | electronics-engineer, pcb-designer |
| M2 | **Done** | Whole layout against all data sheets, pin by pin, written down (gate 6) | hardware-reviewer |
| M3 | **Done** | Layout marked not approved, order stopped. Files exported again after M1 | hardware |
| M4 | **Must**, with the AHRS | Carrier board: limited 5 V, 100 Ω in SCL and SDA. Today a short stops the attitude | interface-engineer |
| M5 | **Must**, with the AHRS | The 12 corrections and the airspeed filter are not in the code. Then review and tests | developer |
| S1 | **Done**, limit set | Block flat within 0.03, but the board may bow 0.75 %: 0.4 over 54 mm. Flattened: about 900 microstrain | mechanical-engineer |
| S2 | Should | HARDWARE_DESIGN.docx to A.02, or marked "history" | hardware |
| S3 | Should | One test list, joined from the five documents that have tests | test-engineer |
| S4 | Should | Supply disturbance test (4.5 to 5.5 V, radio on and off, at most 1 Pa): the only proof for R7 | test-engineer |
| S5 | Should | Price again with filled vias, block and nipples | jlcpcb-expert |
| S6 | Should | Correct the rows in section 3 | hardware |
| N1 | Note | The simulations use the draft's supply paths. Done | electronics-engineer |
| N2 | Note | 4 boards but 1 block and 3 nipples: only one board can be tested under pressure at a time | hardware |

S1: 900 is a rough calculation (even curve, all bow taken out). The steady part is zeroed; the change with temperature is not. Bow 0.75 %
is from
[JLCPCB's page on HDI boards](https://jlcpcb.com/pcb-fabrication/hdi-pcb), seen only in a search result. Our own type of board may differ.

## 7. Not checked

JLCPCB's and JLCCNC's live forms, parts stock, all sources on the web, the code itself, and the data sheets of U1, U5 and D1 against the
layout
(M2). I read the experts' reports, and have not spoken with them.

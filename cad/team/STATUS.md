# Status of the air data board

2026-12-25. **This is the only list of open decisions.** Other documents link here. How we work: [../TEAM_PROMPT.md](../TEAM_PROMPT.md).
Older text (first layout, times, approvals): `git show eb81678:cad/team/STATUS.md`.

**Board and block rev A.02 are finished on paper, except row 16. Nothing is ordered, built or measured.**
The software has started and is not reviewed: [HANDOVER.md](HANDOVER.md).

## Decisions

**DECIDED** = the customer's own words, or a commit that shows them, with date. **ASSUMED** = our advice, used until the customer answers.
**OPEN** = no answer, and work waits. Times are local, 2026-12-25. Numbers are never used again.

| # | Question | State | Proof, or advice |
|---|---|---|---|
| 1 | Swap switch channels 0 and 2 | DECIDED | 00:56: "1: ja 2: b, 3:ja" |
| 2 | Free a locked I2C switch: B, switched 5 V on a carrier board | DECIDED | 00:56, the same answer |
| 3 | How many boards? | OPEN, before an order | Advice: 4. The panel gives an even number. 154 to 260 USD, **without filled vias** |
| 4 | R13 from Vishay, C511457 | DECIDED | 00:56, the same answer |
| 5 | TPS7A2033 and PCA9548A as spares for U1 and U5 | OPEN, before an order | Advice: yes, if the first choice is out of stock |
| 6 | At the DevKit: 2 x 100 Ω in SCL and SDA; 47 Ω 1 W in 5 V until row 2 is built | ASSUMED | Needed before fault tests and flight |
| 7 | Which DevKit? | DECIDED | ESP32-S3-DevKitC-1 v1.1, WROOM-2-N32R8V: customer's photo and USB, commit 87399d5. Measure the header distance |
| 8 | Carrier board for GPS, gyro, compass, DevKit and internal pressure module, later | DECIDED | 10:17: "vi kommer senare behöva ett bärarkort" |
| 9 | Is there a TE tube? | OPEN, before zero and vario are tested | Look in the aircraft. If not: T-piece to the static hose |
| 10 | Outside temperature sensor | ASSUMED: no | 10 degrees wrong is 2 % of true airspeed |
| 11 | Store the zero? | ASSUMED: no | Set before each flight |
| 12 | Supply in the aircraft | OPEN, before flight | No advice yet |
| 13 | Move H9 and H10, the block fits one way only | DECIDED | 09:18: "ja, kör på aluminium 6061 ...", to a question about both. Replaces the no of 01:05 |
| 14 | Holes H5 to H10 3.4 mm | DECIDED | 01:07: "1: ja 2: ja gör det." |
| 15 | Block: deeper G1/8 drill, M3 x 8, hole tolerance ±0.1 | DECIDED | 01:07, the same answer |
| 16 | **Board under the block** (port order TE, Ptotal, Pstatic) | DECIDED, **not finished** | 16:50: "pcb ska vara nedåt i lådan". Replaces the sketch approved at 10:25, with the board above. See below |
| 17 | Which aircraft, EASA or Annex I? Which hose? Own probes or T-pieces? | OPEN, hose before nipples are made, the rest before flight | Look and measure. Ask a technician first |
| 18 | Block of aluminium 6061 | DECIDED | 09:18: "ja, kör på aluminium 6061". Black and anodised stood in the question |
| 19 | Vias in the chambers, all filled and capped | DECIDED | 09:24: "borras hål skall det fyllas för täthet. men ok att borra. lösning 1" |
| 20 | 100 nF at both supply pins, as Bosch draws it | DECIDED | 09:41: "på 2 alt B. gör 1-3" |
| 21 | Block grounded through its screws | DECIDED | 09:50: "blocket jordas med skruvarna som drar fast det underifrån" |
| 22 | Board 70 x 40, no H1 to H4. Block 30.2 deep, nose 4.2. Wall 4 mm, opening 55.0 x 24.0, holes 4.3, M3 x 10. No shims | DECIDED | 10:32: "Jag bestämmer: ...", with these numbers |
| 23 | The box: made by JLCPCB, designed later with the carrier board | DECIDED | 10:15 and 10:17: "därför vi inte desigan lådan nu" |
| 24 | Material and tolerance of the box | OPEN, when the box is designed | Advice: black PA12 (MJF), ASA in reserve. Sample of the wall first |
| 25 | Metric units everywhere | DECIDED | Commit 87913cd |
| 26 | How are the nipples for the aluminium block made? | OPEN, before an order | 16:33: "kan inte betala $76 per nippel". For the bench: one printed piece with nipples, [README](../airdata/block/print/README.md) |
| 27 | How exact must the airspeed be? | ASSUMED: 5 km/h at 80, shown as "about" | Calculated today: 2 to 3 |
| 28 | Search for the board only 5 s after power-on | ASSUMED: yes | Simplest. A cable that was loose at start then needs a restart. The old rule, search for ever, was ours too |
| 29 | New phone app and new firmware together | ASSUMED: yes | With version 9 the old app shows no horizon |
| 30 | Zero with a button on the PC only | ASSUMED: yes | The phone cannot send |
| 31 | Air data off after a crash until the next power-on | ASSUMED: yes | |
| 32 | May the filter use airspeed? | OPEN | **Not without a yes.** Decide with real recordings |
| 33 | How fast is the vario? | ASSUMED: two filters of 0.5 s | Change after recordings |
| 34 | Print deviations from JLCPCB's advice: outlines 0.12 mm, J1 0.8 mm from the edge | ASSUMED: accepted | Library outlines may print thin. The plug must reach J1. Tell JLCPCB |

### Row 16: what still says the opposite

With the board under the block, water in a hose runs **towards** the sensors. The old advice was the other way up for that reason. The cure must be
hoses that lead downwards from the nipples, and water traps. This must be checked when the files are changed.

| File | Says |
|---|---|
| `airdata/block/airdata_block.sc`, `.step`, `-drawing.pdf` | Names are upright with the board above |
| [MECHANICS.md](../MECHANICS.md), lines 50, 55, 82, 146 and 182 | Which way is up in the box (screw holes, free space), mounting position, water rule, engraving |
| [AVIONICS.md](../AVIONICS.md), lines 13, 77, 155 and 183 | Board above, same order as LXNAV |
| [airdata/README.md](../airdata/README.md), lines 137 and 143 | "Board above (advised)" |
| [README.md](../README.md), line 84 | "Decide which way the unit is mounted" |
| `HARDWARE_DESIGN.docx`, `airdata/block/MECHANICAL_DESIGN.docx` | Board above. Also old revisions |

Already right: the 3D print and its README. Not checked: whether the names on the circuit board read well from the side that is seen.

## Accepted deviations in the layout

Measured on the draft before A.02; not measured again after it.

| Accepted | Why |
|---|---|
| Library outlines 0.12 mm wide, 0.10 mm from 0402 pads. JLCPCB says 0.15 | They carry no information |
| D1's 5 V pin is a branch, 3.2 mm on L4 | 5 V must cross SCL or SDA somewhere |
| Ground vias 1.03 to 1.16 mm from C1, C2, C10. Target 1 | Gives 0.35 mm from via to pad |
| 0.2 mm supply at the sensor pins on one side | Small pins, very low current |
| Some positions not on the 0.5 mm grid | Clearances come first |
| Sensors are near screws, against Bosch's advice | The screws hold the block |

## Remaining work

| What | Waits for |
|---|---|
| Finish row 16, then `cad/check.py` and a review | - |
| Software, one piece at a time | - |
| Both Word documents to A.02, or marked as history | - |
| Panel for JLCPCB, 70 x 96 mm, routed, no V-cut. Not drawn | Rows 3 and 16 |
| Ask JLCPCB about 0.65 mm between 0402 and BMP581, and the price of filled vias | An order is wanted |
| One test list for the first board, joined from the five documents that have tests | - |
| Carrier board with limited 5 V. **Without it a short in the cable stops the attitude** | Customer says start |
| Cable, marked at the DevKit end | - |

## Risks

| Risk | What we do |
|---|---|
| 5 V shorted in the cable stops the ESP32-S3 **and the attitude** | Rows 2 and 6. No flight without protection |
| A filled via leaks into a chamber | Order "Epoxy Filled & Capped", leak test every board |
| Late order | By 15 January 2027, before Chinese New Year |
| Fit is only calculated | Measure the sample of the wall before the block is ordered. Try the first parts by hand |
| The module may be used at -40 to 65 °C, and WROOM-2-N32R8V is end of life (data sheet v1.7) | Air through the box. Choose again with the carrier board |
| JLCPCB turns a part or the panel wrong | Look at the preview before paying |
| KiCad has an old board open and saves over the new one | Close KiCad before files are changed |

# What the documents say about placement and routing

Collected 2026-12-25 for the air data board. Files and addresses: [README.md](README.md). Page = page in the PDF.

- **Required**: the document says "must", "shall" or "required", or gives a limit.
- **Recommended**: "should", "recommended", "as close as practical", or only drawn in an example.
- **Our own judgement**: not in any document. May be wrong.

The figures named here were looked at as pictures, not only as text.

## BMP581 (U2, U3, U4)

DS = data sheet BST-BMP581-DS004-13. HS = handling, soldering and mounting BST-BMP5xy-HS000-00 (all BMP5xy, July 2021;
the text often says BMP580).

**Required**

- All VSS pins (3, 8, 9) to GND. CSB (6) to VDDIO for I2C [DS table 28 and 6.2 p46; 6.2.3 p48]
- Clearance above the metal lid at least 0.1 mm [HS 7.1 p10]
- Protect the sensor from all liquids, in production and in use. No board wash with the hole unprotected [HS 7.1 p10,
  p11]
- No direct light on the hole in the lid during operation [HS 7.1 p11]
- Not close to parts that heat up fast [HS 7.1 p10, p11]
- Solder at least 25 µm high after reflow (DS). Sensor at least 50 µm above the board (HS). They differ [DS 8.4.2 p71;
  HS p15]

**Recommended**

- **No vias and no traces under the sensor.** Not said which layers [DS 8.2 p69; HS 3.2 p5]
- **No solder mask under the sensor**, opening 20 µm larger on each side. Mask or anything else that touches the
  sensor from below can harm the measurement [DS 8.2 p69]
- Pads = footprint + 25 µm on each side, at least 200 µm between pads [DS 8.2 p69; HS 3.2 p5]
- Pads 0.325 x 0.3 mm; rows 1.525 mm apart; pitch 0.5 mm; outer square 2.2 x 2.2 mm (not explained in the text) [DS
  figure 32 p69]
- **100 nF at VDDIO and 100 nF at VDD**, each to GND. The figures show no distance [DS figures 26 and 28, p48, p49]
- 10 Ω in series with VDD and with VDDIO, before the 100 nF, if the supply can rise faster than 10 µs [DS 6.2.5 and
  figure 28, p49]
- INT (7), if not used, to GND, with the interrupt disabled [DS 6.2 p46]
- GND pins to a common ground, ideally a plane, as close to the sensor as possible [HS "Radio interaction" p10]
- Long signal lines: shield them with a ground plane next to them [HS p10]
- Not close to antennas (LTE, 5G, WiFi) [HS p10]
- Not close to the board edge, a push button or a very hot spot. **No distance is given** [HS 7.1 p10, p13]
- Not close to a point where the board is fastened. **No distance is given** [HS 7.1 p10, p14]
- Not at a stress maximum, for example where the diagonals between four screws cross. Remove fastening points that are
  not needed: three define a plane [HS p16]
- No resin, underfill or cleaning residue on or under the sensor [HS 7.1 p10, p14, p15]
- Stencil at least 60 µm thick; no paste outside the pads; no vapour phase soldering; no rework [HS 3.2 p5]

**Our own judgement**

- The present footprint has the pads of figure 32 and a mask opening of 2.24 mm: 2.2 mm + 20 µm on each side.
- Copper pour under the sensor is not mentioned. Keep it out of the middle on L1. The unbroken ground plane on L2 is
  not a "trace" and should stay. No tracks on L4 under a sensor either.
- Place the 100 nF nearest to pins 1 (VDDIO) and 10 (VDD), then the 1 µF. Both pins have one supply here.
- The block needs its screws near the sensors, and those positions are fixed. This goes against the advice about
  fastening points. It must be tested, and zeroing before flight removes an error that stays constant.
- Same copper pattern around all three sensors, so that heat and stress are alike.

## LP5907 (U1, SOT-23-5)

SNVS798Q, July 2025.

**Required**

- Input capacitor at least 1 µF, **at most 1 cm from IN**, returned to a clean analog ground [7.2.2.4 p15; 7.2.2.7
  p16]
- At least 1 µF at OUT; never less than 0.7 µF in reality [5.6 p6; 7.2.2.7 p16]
- ESR of the output capacitor 5 mΩ to 500 mΩ [7.2.2.5 p15]
- Ground of C_IN and C_OUT back to the GND pin with copper **as wide and short as practical** [7.4.1 p17]
- **No long or narrow tracks and no vias** in these connections [7.4.1 p17]

**Recommended**

- C_IN and C_OUT on the same side as the regulator, as close to it as practical [7.4.1 p17]
- C_OUT may be up to 10 cm away (stability). Close gives the best performance [7.2.2.7 p16; 7.4.1 p17]
- OUT to the capacitors: tracks as wide as possible, close to the ground layer. If vias are needed: as many as
  possible [7.2.2.7 p16]
- Example: C_IN beside pins 1 and 2, C_OUT beside pin 5, GND copper through under the part and out to both capacitors,
  NC (pin 4) not connected [Figure 7-4 p17]

**Heat:** 193.4 °C/W from junction to air for SOT-23-5 (5.4 p5). The data sheet gives no copper area for this package.

**Our own judgement:** the heat is small at the few mA this board uses, but keep U1 as far from the sensors as the
layout allows.

## TCA9548A (U5, TSSOP-24)

SCPS207H, September 2024, 8.4.

**Required**

- GND pins with low impedance to the ground plane: wide pours **and several vias** [8.4.1 p24]
- SDn and SCn tracks as short as possible and narrow, to keep the capacitance low. Example 5 to 10 mil (0.13 to 0.25
  mm) [8.4.1 p24]

**Recommended**

- Ground plane on an inner layer [8.4.1 p24]
- Two capacitors at VCC, a large and a small one. No values in 8.4 [8.4.1 p24]
- Example: both capacitors at the end of the part, between VCC (24) and GND copper beside A0 (1), three vias in each
  copper area [Figure 8-8 p25]
- Pull-ups on one common supply plane when all voltages are the same. The example has them at the tracks, close to the
  part [8.4.1 p24; figure 8-8 p25]
- Matched impedance and differential pairs are not needed for I2C [8.4.1 p24]

## USBLC6-2SC6 (D1, SOT-23-6)

DS4260 rev 7.

**Required**

- Tracks from data lines to I/O, from supply to VBUS (5) and from ground plane to GND (2) **as short as possible**
  [2.3 p6]

**Recommended**

| What | Source |
|---|---|
| **As close to the connector as possible** ("Important") | 2.3 p6, note |
| Lead each line **through** the part: in on 1 and 3, out on 6 and 4. No branches | Figure 17 p11 |
| 100 nF between VBUS (5) and GND (2), beside the part | Figure 17 p11 |
| Pads 0.60 x 1.20 mm, pitch 0.95 mm, 1.10 mm between the rows, 3.50 mm overall | Figure 19 p13 |

Why: ST assumes about 6 nH for a track 10 mm long and 0.5 mm wide, and that adds overvoltage (2.2 p4).

**Our own judgement:** C10 is that 100 nF. The order from the cable should be J1, D1 with C10, FB1, R13, C1, U1. GND
vias directly at pin 2 of D1.

## JST GH, SM04B-GHS-TB (J1)

Catalogue sheet eGH, no revision number. JST calls the dimensions a guideline (in the older sheet at LCSC, p1 note 3).

**Recommended, side entry type** (PDF p2, "PC board layout")

- Signal pads: 0.6 mm ±0.05 wide, pitch 1.25 mm ±0.05, from 3.7 to 5.4 mm above the lower edge of the tab pads: 1.7 mm
  long
- Tab pads: 1.0 x 2.7 mm ±0.1
- Last signal pad (centre) to inner edge of the tab pad: 1.35 mm ±0.1
- Header with cable housing, front to back: 7.15 mm; height 4.35 mm

Nothing is said about soldering the tabs, about the net, or about the distance to the board edge.

**Our own judgement:** always solder both tabs, on GND copper with vias, for strength. Opening at the board edge.

## BLM18KG601SN1D (FB1)

JENF243A-0003AC-01.

**Required:** the bead must not get mechanical stress when the board bends (10-5 p11).

**Recommended**

| What | Source |
|---|---|
| Reflow lands: gap 0.7 mm, overall 1.8 to 2.0 mm, width 0.7 mm | 10-1 p9 |
| As far away from screw holes as possible | 10-5 (3) p11 |
| Turn the long side so that bending does not stretch it | 10-5 (1) p11 |
| Extra care with heat when it is close to hot parts | 10-6 p11 |

**Note for the customer:** Murata asks to be contacted before use in aircraft equipment where a fault can cause harm
(9-2 p9).

## Samsung capacitors (all C)

Catalogue November 2015. Not in it: distance to screws or board edges.

**Recommended:** land width b between 2/3 W and W, land outside the part a between 2/3 T and T (W = width, T =
thickness). Much solder gives more stress and cracks. PDF p76, section 2.

**Our own judgement:** at least 3 mm from screw holes, and the long side across the direction of bending.

## UNI-ROYAL resistors (all R)

V.3, 2019-02-12. **Recommended** lands (section 8, p5):

| Size | Gap | Land length | Land width | Overall |
|---|---|---|---|---|
| 0402 | 0.50 ±0.05 mm | 0.45 ±0.05 mm | 0.5 ±0.05 mm | 1.4 ±0.05 mm |
| 1206 | 2.0 ±0.1 mm | 1.1 ±0.1 mm | 1.6 ±0.1 mm | 4.2 ±0.1 mm |

## JLCPCB, 4 layers, 1 oz outside

Web pages, read 2026-12-25. They can change: check when ordering.
[Capabilities](https://jlcpcb.com/capabilities/pcb-capabilities), [stackups](https://jlcpcb.com/impedance), [via
covering](https://jlcpcb.com/help/article/pcb-via-covering).

**Limits**

- Track and space, multilayer 1 oz: 0.09 / 0.09 mm
- Via, hole / diameter: 0.15 / 0.25 mm; diameter at least 0.1 mm larger than the hole, 0.15 mm preferred
- Via without extra cost: A hole of 0.2 or 0.25 mm needs a diameter of at least 0.45 mm. Holes of 0.15 mm and less
  always cost more
- Ring of plated holes, multilayer 1 oz: At least 0.15 mm, recommended 0.20 mm
- Hole to hole: Vias 0.2 mm, pads 0.45 mm
- Hole to track, outer layers: Via 0.2 mm; plated hole 0.28 mm (0.35 recommended); unplated hole 0.2 mm
- Hole to copper, inner layers: Via 0.2 mm; plated pad hole 0.3 mm
- Unplated hole: At least 0.5 mm
- Copper to routed board edge: 0.2 mm; V-cut 0.4 mm
- Pads of different nets: 0.15 mm; pad to track 0.1 mm
- Mask between pads: 0.10 mm; black and white 0.13 mm. Mask opening to the next track 0.09 mm
- Silkscreen: Line 0.15 mm, text 1.0 mm high, 0.15 mm from pads

**Vias, covering**

- Tented: Hole ideally at most 0.4 mm, never above 0.5 mm. Full covering is not promised
- Plugged with mask ink: At most 0.5 mm. **No mask opening on either side, and at least 0.35 mm from other mask
  openings (pads)**
- Via in a pad: Needs filled and capped vias. Free only from 6 layers, so extra cost here

**Stackup JLC04161H-7628:** L1 0.035 mm, prepreg 0.2104 mm, L2 0.0152 mm, core 1.065 mm, L3 0.0152 mm, prepreg 0.2104
mm, L4 0.035 mm. Dielectric constant 7628: 4.4. Core: 4.6.

**Our own judgement**

- L1 is 0.21 mm from the ground on L2: signals belong on L1. L4 sees L3, so an L4 track over +3V3 has no ground beside
  it.
- Stay with the board's present via, 0.6 / 0.3 mm: a ring of 0.15 mm and no extra cost by the rules above. The project
  file allows 0.5 / 0.3 mm. That ring is 0.10 mm: allowed by the via rule, but less than for plated holes.
- Keep vias at least 0.35 mm from pads, so that they can be plugged.

## Not found

- A distance in mm from the BMP581 to screws, board edge, heat or its capacitors. Bosch gives none.
- Whether "no vias or traces under the sensor" includes the inner layers.
- A TI document about layout only. The layout sections of the two TI data sheets were used.

# Ordering the air data board at JLCPCB

Written 2026-12-25 by jlcpcb-expert, from public pages only. Nothing was uploaded, quoted or ordered.
**Prices, stock and options change: the order form decides.** "Experience" = common practice, without a source.
"Assumed" = my guess.

**Nothing is ordered now: we only prepare** (customer, 2026-12-25). Read stock, prices and rules again before an order.

## The five things that matter most

1. **Standard assembly, not Economic.** JLCPCB marks the BMP581 "Standard Only", X-ray "Required" [1].
2. **The board is too small on its own.** Standard needs 70 x 70 mm, edge rails and fiducials [2]. Ours is 70 x 38:
   order a panel, **routed with breakaway tabs, not V-cut**.
3. **Select parts by C-number only.** Several other makers sell parts with the same name (see the BOM).
4. **Check pin 1 of U1 to U5, D1 and J1 in the preview.** Our position file has KiCad's angles, without correction.
5. If an order comes this winter: before about 15 January 2027, or expect delay around Chinese New Year (6 February).

## Order form, step by step

Names of buttons may differ. Rows marked (?) were not found on a public page: look for them in the form.

| Field | Choose |
|---|---|
| Gerber file | `production/airdata-gerbers.zip`, exported again after the last layout change |
| Layers, thickness | 4, 1.6 mm |
| Layer order | `F_Cu`, `In1_Cu`, `In2_Cu`, `B_Cu` |
| Stackup | JLC04161H-7628, outer copper 1 oz |
| Delivery format | **Panel, 1 column, 2 rows, 2 mm routed gaps, tabs, 5 mm rails**. 70 x 92 mm, see Panel |
| Quantity | Counts **panels**, not boards [3] |
| Surface | **ENIG**. Costs extra since July 2026, about $20 per m² more than OSP [4]: little for us |
| Via covering | **Epoxy Filled & Capped, all vias.** Costs extra on 4 layers. The Gerber files do not carry this choice. **Never tented only:** 21 vias lead into the pressure chambers, and an open one leaks |
| Bow of the board | Ask for **at most 0.5 %** in the remarks. JLCPCB's blog says it is possible on request; 0.75 % is normal |
| Confirm production file | Yes. Compare the panel, the rails and the layers with KiCad before approving |
| Assembly | **Standard**, top side only |
| Tooling holes, fiducials | In the rails [5]. In our own panel we must draw them |
| Confirm parts placement | **Yes**, $0.45 [6] |
| Board cleaning (?) | **No**. Do not choose conformal coating: it includes cleaning [7] |
| Bake components (?) | No. All parts with a stated level are MSL 1 |
| Remove edge rails | Your choice, costs extra [5]. Experience: let them do it, or cut; do not bend by hand |
| BOM and positions | `airdata-bom.csv`, `airdata-positions.csv` |
| Panel data question | "Single Piece, please help me repeat the data" [8] if our files show one board |
| Payment | **Review Before Payment**: checked first, parts reserved up to 7 days, one final price [9] |

**Remark, ready to copy.** JLCPCB says that remarks take longer to review [10], so keep it to this:

> U2, U3, U4 (BMP581) are pressure sensors with an open vent hole. Do not wash the boards, no ultrasonic cleaning,
> no coating, no liquid on these parts. J1 is an edge connector, its position is intended. Bow and twist at most 0.5 %, please.
> The six bare copper rings on the back are intended.

JLCPCB uses no-clean paste and does not wash by default [11]. The remark guards against an exception, for example after
hand repair. I found no page that promises to follow it. Bosch forbids washing with an open hole (HS000-00, p11) and
advises against rework (p5).

### Panel

Rail 5, gap 2, board 38, gap 2, board 38, gap 2, rail 5: **70 x 92 mm**, calculated. The width is exactly the least
that Standard assembly takes.

- **No V-cut.** J1 stands 0.8 mm from the lower edge, its tabs 0.55 mm. JLCPCB advises 1.0 mm to a V-cut, 2.0 mm for
  tall or sensitive parts, and no V-cut on edges with round corners [28]. Ours are round.
- Tabs with mouse bites: at least 5 mm wide, bites 0.5 to 0.8 mm, 0.2 to 0.3 mm between them [27].
- Tabs only on the long edges, and **none between x = 104 and 130 on the lower edge** (C2, U1, C1, R13, FB1, J1).
- Fiducials 1 mm, mask opening 2 mm, 3.85 mm from the panel's edge. Tooling holes 2 mm.
- J1's plug goes in after the boards are apart, so it does not meet the rail.

Not confirmed: that the form takes this for assembly, and the quantities.

| Way | Result |
|---|---|
| A. JLCPCB makes the panel, 1 x 2 | 2 panels = 4 boards, 5 = 10. Their page describes V-cut: ask for tabs first |
| B. We draw the same panel | The surest result. The panel is not drawn yet, and must be checked |
| C. Own panel, one board with wide rails, 70 x 70 mm | Exactly 5 boards. Must also be drawn |

## BOM

Stock and price for one piece: a third-party copy of JLCPCB's list [12], checked there 22 to 24 December.
**Not confirmed on JLCPCB's own page**, which showed me no stock. All 14 numbers match our maker's part, value and
package. B = Basic, E = Extended. In Standard assembly every type costs a $1.53 feeder fee, Basic too [6].

| Parts | LCSC | Part | Type | Stock | $ each | Risk |
|---|---|---|---|---|---|---|
| U2 U3 U4 | C5362283 | BMP581 | E | 16 108 | 2.83 | **High**: no equal second source |
| U5 | C130026 | TCA9548APWR | E | 14 947 | 0.81 | Low |
| U1 | C80670 | LP5907MFX-3.3/NOPB | E | 32 656 | 0.17 | **Look-alikes** |
| D1 | C7519 | USBLC6-2SC6 (ST) | E | 40 338 | 0.18 | **Look-alikes** |
| J1 | C189895 | SM04B-GHS-TB(LF)(SN) | E | 110 108 | 0.31 | Low |
| FB1 | C85833 | BLM18KG601SN1D | E | 1.3 M | 0.02 | Low |
| C1 | C15850 | CL21A106KAYNNNE | B | 9.1 M | 0.07 | Low |
| C2 C3 C5 C7 | C15849 | CL10A105KB8NNNC | B | 12 M | 0.02 | Low |
| C4 C6 C8 C9 C10 C15 C16 C17 | C1525 | CL05B104KO5NNNC | B | 42 M | 0.004 | Low |
| C11 to C14 | C52923 | CL05A105KA5NQNC | B | 12 M | 0.008 | Low |
| R1 R2 | C25879 | 0402WGF2201TCE | B | 4.8 M | 0.001 | Low |
| R3 R4 R5 | C25077 | 0402WGF100JTCE | B | 2.2 M | 0.001 | Low |
| R6 to R12 | C25900 | 0402WGF4701TCE | B | 14 M | 0.002 | Low |
| R13 | C511457 | CRCW120610R0FKEAHP (Vishay) | E | 347 874 | 0.06 | Low |

**Second sources.** Use one only after the customer has said yes. Capacitors and resistors keep size and value.

| For | Use | Difference |
|---|---|---|
| U1 | C2862740 TPS7A2033PDBVR (TI), 59 556 | Same pins 1 to 5. Input limit 6.5 V, not 6. 7 µV noise. Good |
| U5 | C295762 PCA9548APWR (TI), 3 979 | Same 24 pins, compared in the data sheets. Supply 2.3 V and up. Good |
| U5 | C21198 PCA9548APW,118 (NXP), 9 829 | Listed for 2.3 to 3.6 V. TI's forum: same pins as TI's PCA9548A |
| D1 | C2969755 USBLC6-2SC6Y (ST), 6 465 | By name ST's car version of the same part. Data sheet not checked |
| J1 | None that I trust | C51940118 (XY) is a copy. Its fit with a JST plug is not proven |
| FB1 | C710379 BLM18KG601SH1D, 14 491 | Murata, listed with the same values |
| C1 | C95841 CL21B106KOQNNNE, 555 446 | 16 V, X7R instead of 25 V, X5R. Enough for 5 V |
| C2 C3 C5 C7 | C29936 CL10B105KA8NNNC, 4.2 M | 25 V, X7R instead of 50 V, X5R |
| C4 C6 C8 C9 C10 C15 C16 C17 | C307331 CL05B104KB54PNC, 21 M | 50 V, X7R, Basic |
| C11 to C14 | C29266 CL05A105KO5NNNC, 0.8 M | 16 V instead of 25 V. X5R |
| R13 | C17903 1206W4F100JT5E, 1.3 M | The earlier part. 0.25 W and no pulse data: only for a test board |

**Look-alikes.** Four other numbers have the same name "USBLC6-2SC6": C2827654 (made by TECH PUBLIC), C2687116,
C5261088 and C21713975. Their values differ. C23380874 "LP5907MFX-3.3" is also from TECH PUBLIC, with 51 µV noise
against 10 for TI's. C20538881 "LP5907MFX-3.3/NOPB(MS)" differs too.

**R13 is decided** (customer, 2026-12-25): Vishay, 0.75 W. Plugging in gives 5.2 W peak and 0.17 mJ in simulation. The
maker's curve allows about 100 W for 0.1 ms (Vishay 20043, p5, read by electronics-engineer).

**How many to buy.** JLCPCB adds extra parts for losses and does not return them. I found no table of how many [13]; the
form shows it. For own or pre-ordered BMP581: 3 per board plus 5 (assumed): 17 for 4 boards, 20 for 5, 35 for 10.

## If the BMP581 is out of stock

| Way | Time | Watch out |
|---|---|---|
| 1. **Pre-order at JLCPCB** | Up to 18 days; if longer, they ask you [14] | No cancelling after the quotation |
| 2. Global Sourcing | 9 to 15 days [15] | No cancelling or return once paid |
| 3. Consign own parts | Price check 2 working days, then shipping via Hong Kong [16] | See below |
| 4. Wait | Mouser and DigiKey pages show 8 to 16 weeks from the factory [17] | |

- Consigning costs 2 %, at least $10, plus a deposit for duty and 13 % VAT [16]. Keep the parts on tape: loose parts
  cost extra [13].
- Order the board **after** the parts have arrived at JLCPCB; that is also their own advice [18].
- Do not mix sources for the same part number in one order [15].
- **BMP580** (C22391138, 6 909 in stock, $1.21) is not equal: less exact, with more noise and drift [19]. JLCPCB lists
  it as MSL 3 and also "Standard Only". Pins and code not compared in the data sheets. Only for a test board.
- BMP585 has another package and does not fit.
- MSL 1 means no baking and no time limit in humid air (DS004-13, p71). The hole must still stay dry and clean.
- **The surest way:** buy the sensors into your JLCPCB parts library first, then order the boards. They can only be
  used for assembly there, not sent to you [1].

## Rotation

Angles are the same in rev A.01 as in the draft final2, 2026-12-25. **Check them again if a part is turned later.** The
correction is what a public KiCad tool uses [20]: community data, not JLCPCB's.
**The preview decides. Never correct twice.**

| Part | KiCad | Correction | Try first | Where pin 1 must be, J1 at the lower edge |
|---|---|---|---|---|
| U1 SOT-23-5 | 180 | +180 | 0 | Lower right |
| D1 SOT-23-6 | 180 | +180 | 0 | Lower right |
| U5 TSSOP-24 | 270 | +270 | 180 | Upper right |
| J1 JST GH | 0 | +180 | 180 | Left, 5 V. Opening towards the board edge |
| U2 U3 U4 BMP581 | 0 | **Unknown** | 0 | Left side, upper of the two pads. The dot on the board |

Capacitors, resistors and FB1 have no direction. Read the pin 1 dot, not the shape of the part.
An older table [21] has -90 for SOT-23, so do not trust any table blindly.

## What usually goes wrong

| Problem | Prevention |
|---|---|
| Part missing on the board | JLCPCB fits only ticked parts [8]. Count: 38 per board, 14 types |
| Part replaced or matched wrongly | Look for the yellow warning. Compare every C-number with the BOM above |
| Part turned | Preview, then "Confirm parts placement", then a look at the pictures they send |
| Not fitted on purpose (DNP) | We have none. An unmatched line is a fault, not a DNP |
| Stock gone between quote and payment | Review Before Payment reserves parts [9]. Do not leave a cart for days |
| Engineer's question, order stops | Production waits for you [22]. Read e-mail daily, answer the same day |
| Expected questions | The panel, and J1: 0.8 mm from the edge, rule 2.5 mm [11]. All other parts keep the rule |
| Change of mind | No cancelling once the bare boards are in production [11] |
| Fewer boards than ordered | Only good boards are fitted, the rest is refunded [11]. Order some spare |
| Fault found late | Complain within three months [11]. They do not test the function: you must |

## Time

| Step | Time | Source |
|---|---|---|
| Review and questions | 1 to 3 days | Assumed |
| Bare boards, 4 layers | 2 to 5 days | [23], for HASL. ENIG may take longer |
| Standard assembly | 4 days or more | [2] |
| Express shipping | 3 to 5 working days | An old JLCPCB FAQ, seen only in a search result |
| Customs | 0 to 3 days | Assumed |
| **Total** | **About 2 to 3 weeks** | Sum, parts in stock |

- **New Year:** I found no JLCPCB notice for 1 January 2027. PCBWay closes for that day; expect about a day.
- **Chinese New Year:** public holiday about 5 to 13 February 2027 [24]. I found no plan from JLCPCB yet. In 2026 the
  factory was closed for four days, builds took about 2 days longer, and **pre-order and global sourcing stopped for
  nine days** [25]. CNC parts took 2 to 3 days longer: this also concerns the pressure block.
- So an order this winter should go by 15 January. Sensors that must be sourced: 8 January (my margins).

## Price, a rough estimate

US dollars. Fees from JLCPCB's price page [6], parts from [12].
**Bare boards and shipping are assumed: I found no current price.**

| Item | 4 boards (A) | 5 boards (B) | 10 boards (A) |
|---|---|---|---|
| Parts, $10.3 a board, plus $5 to 15 for losses | 46 to 56 | 56 to 66 | 107 to 117 |
| Setup 25.56, stencil 8.21, 14 feeders 21.42, placement check 0.45 | 56 | 56 | 56 |
| X-ray at 1.64 each (assumed: per board), solder joints | 7 | 9 | 18 |
| Possible: fixtures, storage, handling | 0 to 41 | 0 to 41 | 0 to 41 |
| Bare boards in a panel, ENIG (assumed) | 25 to 60 | 25 to 60 | 25 to 60 |
| Express shipping (assumed) | 20 to 40 | 20 to 40 | 20 to 40 |
| **Total before duty and VAT** | **154 to 260** | **166 to 272** | **226 to 332** |

**Into the EU**, rules since July 2026 [26]:

- Private buyer, goods up to €150: €3 duty for each customs code. Above €150, or as a company: the normal tariff.
- VAT of your country on top, and since November 2026 a €2 handling fee for each line. Some countries add their own.
- The carrier may charge for paying in advance; the example given is at least €15.
- **Choose DDP if offered**: JLCPCB then collects these charges when you order.

## Before you pay

- [ ] Files exported after the last layout change; date in the zip checked
- [ ] 4 layers in the right order, 1.6 mm, stackup JLC04161H-7628, ENIG
- [ ] **All vias Epoxy Filled & Capped**, in the form and in the price
- [ ] Panel 70 x 92 mm, routed gaps, tabs away from J1 and from the screw holes H5 and H6, fiducials and tooling holes in the rails
- [ ] Holes: H1 to H4 3.2 mm, H5 to H10 **3.4 mm**, all unplated. Block rev A.01 with M3 x 8
- [ ] Board, `.kicad_pro` and `.kicad_dru` all rev A.01, then DRC: 0 findings. See the next section
- [ ] **Standard** assembly, top side, panel data question answered (see the form table)
- [ ] 38 parts a board, 14 types, no warning, every C-number compared. BMP581: 3 a board plus losses
- [ ] Pin 1 of U1 to U5, D1 and J1 compared with KiCad, one by one. Screenshot kept
- [ ] No cleaning, no coating, remark included
- [ ] JLCPCB asked before the order: is 0.65 mm between a 0402 capacitor and the BMP581 accepted? See the next section
- [ ] Placement confirmation on, Review Before Payment chosen
- [ ] Number of panels and of boards understood
- [ ] Delivery date against 5 February, DDP, address and phone number

## Board rev A.01 against JLCPCB's limits

Checked on the draft final2, and again for what changed in rev A.01 (DRC, vias, holes). **It follows JLCPCB's guidelines**, with
the exceptions below. Measured in the files; nothing has been built.

| What, in mm | JLCPCB | Rev A.01 |
|---|---|---|
| Track, gap | 0.09, 0.09 | 0.20, 0.20 |
| Via hole, ring | 0.15, 0.15 | 0.30, 0.15 |
| Hole to hole, unplated hole to copper | 0.45, 0.20 | 0.54, 0.25 |
| Copper to a routed edge | 0.20 | 0.50 |
| Mask between pads | 0.10 | 0.25; none between a BMP581's own pads, on purpose |
| Names and texts: height, stroke, to pad | 1.0, 0.15, 0.15 | 1.0, 0.15, 0.22 |
| Largest via hole for filling | 0.50 | 0.30 |

**To accept by name, project-leader decides:** library outlines are 0.12 wide and 0.10 from the 0402 pads (JLCPCB: 0.15
and 0.15), so may print thin or be cut. J1 is 0.8 from the edge, because the plug must reach it.

**To ask JLCPCB:** the 0402 capacitors in the chambers stand 0.65 from the body of the BMP581. JLCPCB advises 1.0 to QFN and BGA
parts and does not name LGA. They must be close, because Bosch wants them at the pins.

**Copper and hole limits are in `airdata.kicad_pro`, text limits in `airdata.kicad_dru`. Both are needed.** Never put a
copper gap in the `.kicad_dru`: it replaces the 0.20 mm. A first version, 2026-12-25 01:16, did that and was withdrawn.

DRC does **not** see these. Check by eye: silkscreen lines (width, distance to pads), thin mask between pads, vias
near pads, parts near the edge or each other, panel, rotation, parts list and stock.

Trial export: 11 layers in the right order, 164 plated holes 0.3, unplated 4 of 3.2 and 6 of 3.4, paste on all 133 pads
and none on the back, all vias covered on both sides, 70 x 38. The back mask has six openings on purpose: the ground rings under the
block screws H5 to H10. 38 parts, 14 types, R13 = C511457.

## When the boards arrive

1. Photograph the parcel and every board before you touch them. Keep the bag.
2. Count boards and parts. Compare pin 1 of U1 to U5, D1 and J1 with the pictures from the order.
3. Sensors: hole open and clean, no flux or water marks. **Do not blow, wash, or wipe across the hole.**
4. O-ring areas clean and without scratches. Broken edges smooth; no cracks in C1 and C2 near the edge.
5. No power yet: measure 5 V to GND, and 3.3 V to GND. Neither may be a short circuit.
6. Then the test in [airdata/README.md](airdata/README.md), on **one** board first.
7. Report faults with photographs at once.

## Differences from the README and the production files

| Place | Says | Should say |
|---|---|---|
| README, Order 1.2 | "Choose assembly of the top side" | **Standard** assembly; Economic does not take the BMP581 |
| README, Order 1.1 | 70 x 38 mm | In a panel of at least 70 x 70 mm, with rails |
| README, Order 1.4 | Ask for no washing | Right. Also: no coating, and do not order cleaning |
| `airdata-positions.csv` | KiCad's angles | Right for KiCad; U1, U5, D1 and J1 probably need turning at JLCPCB |
| `airdata-bom.csv` | C-numbers and makers' parts | Right, no fault found |
| `production/` | Exported from rev A.01, 2026-12-25 | |

## Not checked

- Stock and price on JLCPCB's own pages, the live order form, and a real quote.
- JLCPCB's own drawing of each part, so the rotation of the BMP581 is unknown. EasyEDA's site, which has them, does not
  allow automated readers.
- Whether "Panel by JLCPCB" is accepted for assembly. An old forum post says no; JLCPCB's assembly page offers it.
- The number of extra parts, and the price of ENIG and of a routed panel.

## Sources, all read 2026-12-25

Pages under `jlcpcb.com` unless named otherwise. `h/` = `jlcpcb.com/help/article/`.

1. `/partdetail/BMP581/C5362283`
2. `/capabilities/pcb-assembly-capabilities`
3. `h/How-do-I-order-a-panel`
4. `/news/jlcpcb-pcb-osp-finish`, notice of 30 July 2026
5. `h/PCB-Panelization`, `h/how-to-add-edge-rails-fiducials-for-pcb-assembly-order`
6. `h/pcb-assembly-price`
7. `h/conformal-coating-spray-service`
8. `h/common-bom-and-cpl-matching-issues-and-explanations`, `h/component-matching-guidelines-for-pcba-orders`
9. `h/review-before-payment-service-for-pcba-orders`
10. `h/instructions-for-ordering`
11. `h/Terms-and-Conditions-of-JLCPCB-Assembly-Service`: 2.3, 4.3, 5.2, 5.3, 5.5, 6
12. `jlcsearch.tscircuit.com`, third party
13. `h/pcb-assembly-faqs-part-2`, `h/consignment-part-terms-conditions`
14. `h/pre-ordering-parts-terms-conditions`
15. `h/pcba-parts-sourcing-instruction`, `h/global-sourcing-parts-order-terms-conditions`
16. `h/how-to-consign-parts-to-jlcpcb`
17. Mouser and DigiKey product pages, regional copies of different dates, seen only in search results
18. `h/component-matching-guidelines-for-pcba-orders`
19. Bosch Sensortec community forum, answer by a moderator, seen only in a search result; `/partdetail/BMP580/C22391138`
20. `github.com/bennymeg/Fabrication-Toolkit`, `plugins/transformations.csv`
21. `github.com/matthewlai/JLCKicadTools`, `cpl_rotations_db.csv`
22. `h/smt-service-lead-time-overview`
23. `h/pcb-fabrication-services-and-production-time`
24. `ncabgroup.com/blog/news/chinese-new-year-2027`
25. `/news/service-availability-during-the-annual-spring-festival`,
    `jlc3dp.com/news/spring-festival-production-shipping-schedule`
26. `h/eu-customs-reform-faq`
27. `/capabilities/pcb-capabilities`, `h/pcb-via-covering`
28. `/blog/technical-guidance-v-cut-panelization-standards`

TPS7A20: `ti.com/lit/ds/symlink/tps7a20.pdf`, p4, p5. PCA9548A: `ti.com/lit/ds/symlink/pca9548a.pdf`, SCPS143G, p3.
Other data sheets: [documents/](documents/).

# Status of the air data board

Owner: project-leader. Written 2026-12-25. Roles and rules: [../TEAM_PROMPT.md](../TEAM_PROMPT.md).
**This is the only list of open decisions.** Nothing is built or measured.

## Board and block rev A.01, 2026-12-25

**The board was drawn again the same day.** The customer rejected the first layout: weak supply routing at pins 1 and 10 of the sensors, and
one 100 nF where Bosch draws two. The customer has approved the new sensor area and asked for the block to be grounded by its screws.

**Do not order: new requirement from the customer, 2026-12-25.** The board and block shall be mounted in a 3D printed box:

- The board is made larger. H5 and H6 stand too near the edge: their ground rings are cut. No ring may be cut.
- The front of the block goes through the wall and ends flush with its outside. A shoulder on the block rests against the inside.
- The block is screwed to the box, so that side forces from the hoses do not reach the board.
- The box is not designed now. Its wall thickness is specified, so that board and block fit it.
- In detail: board edge at least 4.5 mm from the centre of H5 and H6. The edge moves, not the sensors or H5 to H10. The nose of the block
  stands 0 to 0.3 mm out of the wall, never below it. Wall: start from 3.0 mm, 0.3 mm clearance round the nose. At least two, preferably
  four, M3 through the wall into the shoulder. The block carries the board: H1 to H4 must not bend it. No second ground through nose or screws.
- Customer, later the same day: the screw heads may show outside the wall. The box is plastic, **printed by JLCPCB**, and shall hold the
  other sensors too: ESP32-S3, gyro and compass, GPS. So steel near the compass and what the plastic does to radio must be checked.
- **The box waits for a carrier board (customer).** It will hold the GPS, gyro and compass, the ESP32-S3 DevKit and an internal pressure module,
  and must fit the same box. Not designed now. What the air data board fixes for it: J1 at the rear edge, a loose cable between the two
  boards and no stiff joint, so that nothing bends the sensors.
  An internal BMP581 on the same I2C bus must use address 0x47: 0x46 is taken by the sensors behind the switch.
- **Order of work:** mechanical-engineer makes a dimensioned sketch, the customer says yes, then block, board and documents are drawn again,
  then hardware-reviewer. Done when ERC, DRC, parity and unconnected are 0, nothing collides in 3D and the block still fits one way only.

**Before an order, besides that:** ask JLCPCB about 0.65 mm between the 0402 capacitors and the BMP581, draw the panel, get a price with filled vias, measure
the hose, decide the port order. The customer orders, nobody else.

**This replaces board rev C (final2) and block rev D.** Both are drawn, checked and installed in `cad/airdata/`. Nothing is ordered.

| Change | Why |
|---|---|
| Unbroken ground on L1 under the O-rings; the sensor lines pass on L4 | A flat surface to seal against (customer) |
| 7 vias in each chamber; all 164 filled with epoxy and capped | Customer's choice. **Must be chosen in the order form** |
| C15, C16, C17: 100 nF at pin 1. One copper area joins both supply pins and the capacitors | Bosch's figures 26 and 28 (customer) |
| C10 at pin 5 of D1; copper areas at U1 | Data sheets of D1 and U1 |
| Bare ground rings on the back at H5 to H10 | Ground the block through its screws (customer) |
| H9 (91, 68), H10 (109, 68) | Less strain at U3, and the block fits one way only |
| Block of 6061-T6, black anodised | Metal threads, no creep (customer). Price against POM is asked for in the order prompt |

| Check | Result |
|---|---|
| ERC, DRC, parity, unconnected | 0, 0, 0, 0 |
| hardware-reviewer, gate 8 | Each supply pin against its data sheet, on the redrawn board: **yes, the board needs no change.** Corrections in documents only, made |
| Simulations | Run again with the new capacitors: all inside the limits |
| system-design-reviewer, accuracy only | May be ordered, no change of the shape. [MEASUREMENT_REVIEW.md](../MEASUREMENT_REVIEW.md) |

Of the deviations accepted for final2 below, numbers 5, 6, 10 and the line at C10 are gone: EN is on L4. The sections about final2 are history.

## Phase 7, SOFTWARE, opened 2026-12-25 01:43 by project-leader

**Stopped 01:49 by the usage limit, not finished. The times below no longer apply. Go on from [HANDOVER.md](HANDOVER.md).**

The customer said start, and done **before 05:00**. The schematic is frozen, and pins and channels in `INTERFACES.md`
match it. **First gate: without an air data board, the software works exactly as before.** Gates and roles:
[../TEAM_PROMPT.md](../TEAM_PROMPT.md), part 3. No physical board exists: sensors are tested against a simulated one only.

| Until | Who | Result |
|---|---|---|
| 02:05 | software-leader | Breakdown, packet layout and function headers fixed. **Today's firmware measured** on the DevKit, before any change |
| 02:50 | firmware-developer, test-engineer | `air_core` with the simulated board, unit tests pass. Reviewed by 03:05 |
| 03:25 | firmware-developer | Driver, task and packets. Runs on the DevKit without a board. Reviewed by 03:40 |
| 03:50 | display-developer | PC screens and Android accept version 9 and show air data when there is a board. Reviewed by 04:00 |
| **04:00** | software-leader | **Code finished and merged.** After this only corrections |
| 04:25 | test-engineer, code-reviewer | Board tests on COM12, main firmware back, measured again without a board. Review of the whole |
| 04:35 | firmware-developer, display-developer | Corrections, checked again by code-reviewer |
| 04:40 | project-leader | Gates S1 to S5: yes or no |
| **04:45** | Main session | Everything committed |

At most three agents at a time. code-reviewer starts with the first finished piece. The plan's test of one hour without a
board does not fit tonight: about 20 minutes before 04:40, the full hour later. It is **not passed** until then.

## The board: yes to final2, 2026-12-25, by project-leader

**Installed in `cad/airdata/` 2026-12-25 01:34**, with block rev D: ERC 0, DRC 0, parity 0, `production/` exported again. One change after
the approval: the block is no longer left out of the position file, so that KiCad's 3D view shows it. No copper changed, and
`export.py` still leaves it out of JLCPCB's files. Phase 5 is closed.

| | |
|---|---|
| Board | final2, SHA-256 `54226a0785d4...` when approved |
| Schematic | Frozen 01:03, with 3.4 mm holes since 01:07: `83d22ad249be...`, unchanged in final2 |
| DRC, parity, unconnected | 0, 0, 0, run again by project-leader. All 46 parts and holes stand as in final1 (checked) |
| hardware-reviewer, 01:29 | "May be installed", no must fix |
| jlcpcb-expert, 01:32 | Follows JLCPCB's guidelines, no must. Gate 7 passed |
| mechanical-engineer, 01:12 | Block rev D fits final1 in 3D (calculated). Parts and holes are the same in final2 |

## Accepted deviations in final2

| # | Accepted | Why |
|---|---|---|
| 1 | KiCad's library outlines: 0.12 mm lines, 0.10 mm from 0402 pads. JLCPCB says 0.15 | They carry no information. May print thin |
| 2 | D1's 5 V pin is a branch, 3.2 mm on L4 | 5 V must cross SCL or SDA somewhere |
| 3 | Ground vias 1.03 to 1.16 mm from C10, C1, C2. Target 1 | Gives 0.35 mm from via to pad |
| 4 | 0.2 mm supply at the sensor pins, on one side | The pins are small, the current very low |
| 5 | EN cuts the direct ground from C1 to U1 pin 2, about 6 mm round | At most about 5 mA. EN on L4 is possible, by the hardware-reviewer's trial: for a later version |
| 6 | EN is 0.2 mm wide, the one FAIL in `metrics.py` | No supply current |
| 7 | Some positions on a 0.1, 0.05 or 0.01 mm grid | Clearances come first |
| 8 | Advice not followed: sensors away from screws, D1 pin 5, place of C9 and C11 | Block holds the screws; the rest by the layout |
| 9 | J1 at x 122.5, 1.3 mm to a 6 mm screw head at H4 | At H4 no head or washer over 7 mm |
| 10 | A turned block is warned against, not prevented | Customer's decision 13. Test one port at a time |
| 11 | Names C10 and R9 stand away from their parts | 1.0 mm text. **Next change: remove C10's line**, it points at D1 |
| 12 | J1's body is 0.8 mm from the edge. JLCPCB says 2.5 | Edge connector, the plug needs it. Tell JLCPCB in the order |

## Remaining work

| What | State | Waits for |
|---|---|---|
| Panel for JLCPCB, 70 x 92 mm, routed, no V-cut | **Not drawn** | Customer wants an order prepared |
| Carrier board with switched, current-limited 5 V | **Not designed**. Without it a short in the cable stops the attitude | DevKit type (7) |
| Software | Phase 7 is stopped, see above and HANDOVER.md | |
| One test list for the first board | Not written | Boards |
| Cable | Not made. J1's pin order is fixed | |
| Order | **Nothing is ordered.** Part rotation and stock must be checked in JLCPCB's preview | Customer |
| Hardware | **Nothing is built or measured.** All results are calculated or simulated | |

## Decisions for the customer

**Nothing is physically ordered (customer, 2026-12-25). The team only prepares:** order files, parts list and checklist.

Numbers 1, 2 and 4 were decided on 2026-12-25 at 00:55, and 8 in principle with 2. None of the rest stops the schematic.

| # | Question | Advice | Needed before |
|---|---|---|---|
| 1 | Swap switch channels 0 and 2 | **Decided: yes** | |
| 2 | Free a locked I2C switch | **Decided: B**, switched 5 V on a carrier board at the DevKit | |
| 3 | How many boards? JLCPCB's panel gives an even number | **4**. Rough estimate 154 to 260 USD before duty and VAT | Order |
| 4 | R13 from Vishay, C511457 | **Decided: yes** | |
| 5 | TPS7A2033 and PCA9548A as spares for U1 and U5? | **Yes**, if the first choice is out of stock | Order |
| 6 | At the DevKit end: 2 x 100 Ω in SCL and SDA, 47 Ω 1 W in 5 V? | **Yes.** No 47 Ω if 2 B limits the current | Fault tests, flight |
| 7 | Which DevKit is it? | **Answered:** ESP32-S3-DevKitC-1 v1.1 with WROOM-2-N32R8V. Photo: Espressif module, "RGB@IO38", two micro-USB. Read over USB: 32 MB octal flash, 8 MB PSRAM. Compare the header distance with Espressif's drawing by measuring | |
| 8 | A carrier board for DevKit, GPS, gyro and compass, internal pressure module, plugs and protection | **Decided: yes, later.** Needs answer 7 first | Integration |
| 9 | Is there a TE tube? | Look in the aircraft. If not: T-piece to the static hose | Firmware step 5 |
| 10 | Outside temperature sensor? | **Not now.** 10 degrees wrong is 2 % of true airspeed | Integration |
| 11 | Store the zero? | **Not now.** Set it before each flight, from the PC first | Firmware step 5 |
| 12 | Supply in the aircraft? | Not decided, no advice yet | Flight |
| 13 | Move screw holes, so that the block fits one way only | **Decided: yes** for rev A.01: H9 and H10. Still test one port at a time | |
| 14 | Block screw holes H5 to H10 as 3.4 mm | **Decided: yes** | |
| 15 | Pressure block: deeper G1/8 drill, M3 x 8, hole tolerance ±0.1 | **Decided: yes** | |
| 18 | Material of the block | **Decided: aluminium 6061, black anodised** | |
| 19 | Holes in the chambers | **Decided: allowed, if every via is filled and capped** | |
| 16 | Our ports are mirrored compared with LXNAV: TE and Pstatic change places. Turn the unit, or rename the ports? | **Mount it with the board above the block**: then the order is the same, nothing is redrawn ([AVIONICS.md](../AVIONICS.md)) | **Order**: new names change schematic, board and block |
| 17 | Which aircraft, and which hose does it have? Own probes or T-pieces in its lines? | Look and measure. Ask a technician first | Flight |

Later choices about firmware (units, off after a crash, airspeed in the filter): [software plan](../AIRDATA_SOFTWARE_PLAN.md).

## Documents

| Document | Owner | Still to correct |
|---|---|---|
| [ELECTRONICS_REVIEW.md](../ELECTRONICS_REVIEW.md) | electronics-engineer | Join the tests for the first board to one list |
| [INTERFACES.md](../INTERFACES.md) | interface-engineer | |
| [AIRDATA_SENSOR_SETTINGS.md](../AIRDATA_SENSOR_SETTINGS.md) | algorithm-engineer | |
| [AIRDATA_SOFTWARE_PLAN.md](../AIRDATA_SOFTWARE_PLAN.md) | software-leader | |
| [JLCPCB_ORDERING.md](../JLCPCB_ORDERING.md) | jlcpcb-expert | |
| [MECHANICS.md](../MECHANICS.md) | mechanical-engineer | |
| [AVIONICS.md](../AVIONICS.md) | avionics-expert | |
| [documents/](../documents/README.md) | jlcpcb-expert | |
| [airdata/README.md](../airdata/README.md), [SCHEMATIC_RULES.md](../SCHEMATIC_RULES.md) | electronics-leader | |
| [MEASUREMENT_REVIEW.md](../MEASUREMENT_REVIEW.md) | system-design-reviewer | |

## Risks

| Risk | What we do |
|---|---|
| 5 V shorted in the cable stops the S3 **and the attitude** | Decisions 2 and 6. No flight without protection |
| Late order, if the customer wants to order | By 15 January 2027, before Chinese New Year |
| A filled via leaks into a chamber | Order Epoxy Filled & Capped, leak test every board |
| KiCad has the old board open and may save over the new one | The customer closes it without saving |
| Fit of J1's cable, H4 and the block is only calculated | Checked in 3D by mechanical-engineer. Try the first parts by hand |
| The ESP32-S3 module may be used at -40 to 65 °C round it, and WROOM-2-N32R8V is end of life (data sheet v1.7) | Air through the box, keep it out of the sun. Choose the module again when the carrier board is designed |
| JLCPCB's panel or part rotation is wrong | Preview and checklist before paying |

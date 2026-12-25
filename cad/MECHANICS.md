# Mechanics of the air data board: block, seals, screws

Owner: mechanical-engineer. 2026-12-25. **The common source of dimensions for board and block.** Everything here is
calculated or read from documents. **No part has been made or measured.** Checked: board and block
rev A.01, nipple rev A.

**Result: board and block rev A.01 fit.** The customer chose aluminium 6061 and the moved holes H9 and H10 on 2026-12-25.
Nothing is ordered now, only prepared. In depth: [MECHANICAL_DESIGN.docx](airdata/block/MECHANICAL_DESIGN.docx).

**The block fits one way only.** Turned half a turn, the two middle screws miss their holes by 6 mm. The hoses can still be
exchanged, and the pressures then look believable. So test one port at a time (step 3 below).

## Interface

Millimetres. Board coordinates as in KiCad: x to the right, y towards J1. Block coordinates: X = x - 100, Y = 71 - y,
up from the board = Z. The hoses are on the side with low y.

| What | Board | Block | Tolerance |
|---|---|---|---|
| Outline | 70 x 38: x 65 to 135, y 60 to 98 | 54 x 24: x 73 to 127, y 59 to 83 | Board ±0.2 [1] |
| Thickness, height | 1.6 | 23 | Board ±10 % [1] |
| Chamber centres | U2 (82, 71), U3 (100, 71), U4 (118, 71) | X -18, 0, 18; Y 0 | Block ±0.1 |
| Ports | U2 Pstatic, U3 Ptotal, U4 TE | Z 14, pitch 18, G1/8 | ±0.1 |
| Chamber | Parts inside radius 3.2 (body) | Radius 3.5, roof 2.65 above the board | ISO 2768-m |
| O-ring seat | Radius 3.5 to 5.55: unbroken ground copper under solder mask, no ink | Ø11.0, 1.15 deep | +0.1/0; ±0.05 |
| Vias | Seven in each chamber, centres within radius 3.15, **filled and capped**. None from there to 6.25 | | |
| Tracks under a ring | None on L1. On L4 only | | |
| H5, H6, H7, H8 | Ø3.4: (76, 63), (124, 63), (76, 79), (124, 79) | M3: X ±24, Y ±8 | Board ±0.075 [1], block ±0.1 |
| H9, H10 | Ø3.4: (91, 68), (109, 68) | M3: (-9, 3), (9, 3) | The same |
| Mounting H1 to H4 | Ø3.2: (69, 64), (131, 64), (69, 94), (131, 94). Nylon washers on both sides | 4.0 from H1, H2 to block | |
| Under the block | No parts or ink outside the chambers. L1: only ground | Flat within 0.03, Ra 1.6 | 0.05 accepted |
| Beside the block | Parts at least 1.0 from it, ink 0.5 | | |
| Above the board | J1 with plug 4.35 high | Nipples start 7.25 up; top of block 23 | |
| Under the board | Screw heads: at least 5 free | | |

Screws: six M3 x 8 from under the board, head Ø5.5 advised, at most Ø6, no washer needed.
H5 and H6 are 3.0 from the edge: a Ø5.5 head has 96 % of its face on bare copper, a Ø6 head 93 %.
No 7 mm washers at H1 and H5, or H2 and H6, on the same side:
the holes are 7.07 apart. Screwdriver at H1, H2 and H4: shaft at most Ø6.

## Fit, calculated in 3D

| Check | Result |
|---|---|
| Overlap | None, except the nipples' threads in the block's |
| BMP581, at most 0.8 high (DS004-13 p1), to the roof | 1.8 with solder. Bosch asks 0.1 (HS000-00 p10) |
| Chamber capacitors to the block | 0.78; 0.63 with the block 0.48 off centre (worst case) |
| Furthest capacitor corner, and the ring's inner edge | Radius 3.02 (pad 3.15) and 3.72. Worst ring 3.48 |
| C3, C5, C7 to the block | 1.1 |
| J1 to a 6 mm head, a 7 mm washer at H4 | 1.4 and 0.9. The plug itself 3.3 to the head |
| J1 to the block | 9.3. Cable and hoses leave on opposite sides |
| Nipples | 4.5 between collars, 7.6 above the board |

The plug reaches 2 to 3 mm outside the board edge (estimated). Leave 15 mm more for the cable bend (judgement).

## Rules and checks of the block

| Subject | Rule and source | Ours | Verdict |
|---|---|---|---|
| Groove depth, ring 1.5 | 1.10 to 1.20 [2 p59] | 1.15 ±0.05 | Good |
| Groove width | 2.1 to 2.3 [2 p59] | 2.00, but open inwards | Good |
| Squeeze, static face | 13 to 36 % [2 p52] | 23 %; 15 to 30 with tolerances | Good |
| Fill | Never full | 77 %; 64 to 89 | Good |
| Ring in seat, pressure from inside | Ring OD at least the seat's [2 p51] | 11.0 in 11.0 | Good |
| Surface against the ring | Ra 1.6, Rz 6.3, Rt 10 µm [2 p56] | Block 1.6. Board: flat ground under solder mask | Good; test |
| Wall | Plastic: 1.5 advised, 1.0 least [3]. Metal needs less | 1.5 at the outer M3 threads | Good |
| Blind thread, free end | Half the hole diameter [3] [4] | M3 1.5 of 1.25, G1/8 4.5 of 4.4 | Good |
| Thread length | At most 3 diameters [3] [4] | M3 2.3, G1/8 0.7 | Good |
| Screw in the thread | 2 diameters, a rule of thumb | 2.1; 2.0 to 2.3 | Good |

- **Flat copper under the ring.** No track crosses a ring on L1, so there are no 35 µm steps to fill. The lines leave the
  chamber through vias and pass on L4.
- **Vias in the chamber.** 21 holes of 0.3 mm. One open hole costs about 0.8 km/h with a 2 m hose (calculated). They must be
  ordered "Epoxy Filled & Capped". JLCPCB does not promise that they are airtight, so test every board.
- **Screws.** Three rings push with 110 N, at most 190. One M3 thread in 6061 holds about 10 000 N (calculated): the screw
  fails first. Tighten to 0.4 Nm: about 670 N each (friction 0.2 assumed).
- **Stress on the sensors.** Largest strain at U2, U3, U4: 157, 264, 157 microstrain with a flat block (thin plate model). With
  the old holes 203, 359, 218. The rings are the load, not the crossing of the diagonals. **Flatness matters more than the
  holes:** a face 0.03 out of flat can give 510 at U3, 0.1 can give 1300. Trust the direction, not the numbers. Bosch gives
  none, only warnings about nearby screws (HS000-00 p14, p16). The constant part is zeroed before flight, the part that
  follows temperature is not.
- **Grounding the block.** Each of the six screw heads rests on a bare copper ring on the back of the board, connected to GND.
  The way is GND, ring, head, thread, block. The M3 threads must be free from anodising. A block without ground could
  charge from the hoses and spark to parts 0.8 to 1.8 mm away. H1 to H4 are isolated
  by solder mask only: use nylon washers. The block and metal nipples must not touch the airframe, or there is a second ground.
- **A bowed board** is pulled flat by the screws. 0.31 mm of bow over the block (the 0.75 % of IPC) gives about 920
  microstrain at U3, 0.1 mm about 480 (calculated). Nearly all is steady and zeroed. Limit for the bare board: 0.15 mm
  along, 0.05 mm across (judgement).
- **Screw length.** M3 x 8 through 1.6 mm reaches 6.4 into the block: 5.9 to 6.9 with board ±10 % and screw ±0.3
  (assumed). The thread is 7.0 deep, the drill 8.5: it never bottoms. With a 0.5 washer it reaches 5.4 to 6.4.
- **Temperature.** 6061 grows 23 ppm/K, FR4 about 14. From 20 to -30 °C the outer screws move 0.011 mm of the 0.20 that is free.
- **Walls.** Drill points and full threads included: M3 to port 2.4, M3 to O-ring seat 2.44, M3 to the short side 1.5, port
  to port 8.3, port to the top 4.1. All others are larger.
- **Off centre.** At the very worst the chamber capacitors could touch the inside of a thick ring (3.50 against 3.48).
  With random errors added there is about 0.2 left. The seal itself is further out.
- **Machinability (SolidCraft).** No finding on the body: no undercut, no hole too deep. All findings are in the
  engraved text. The drawing allows rounded corners there.
- **Leaks between pressures.** Port to port 8.3 mm of solid metal. A leak at a ring goes to the
  open gap under the block, so to cabin air, not to the next port.
- **Light.** Black block, a bend in every channel, and an unbroken ground plane under the sensors. Test with a lamp.
- **Water.** Water runs to the lowest point. **Never mount the board flat with the block on top:** the sensors are
  then lowest. Mount it with the nipples pointing down, or the board above the block. Bosch forbids all liquids
  (HS000-00 p10).
- **Tools.** Own nipple: 7 mm spanner, room enough. Bought nipple of 13 or 14 mm: an open spanner hits the neighbour
  (estimated). Use a deep socket.

## Findings

| # | Level | What | Cure |
|---|---|---|---|
| 1 | Solved in rev A.01 | The block fitted half a turn wrong | H9 and H10 moved to the same side |
| 2 | **Must**, README | Bought nipple, 8 mm thread: bottoms in the 7 mm thread | 7.5 with 1 mm washer, 6.5 without |
| 3 | Should, back of the board | An earlier layout said "Block screws M3 x 6" | M3 x 8, corrected |
| 4 | Should, assembly | O-rings can fall out | Block upside down, rings in, board on top |
| 5 | Should, mounting | Four screws on an uneven surface bend the board | Three points, or soft washers |

Festo N-1/8-P-6 [6]: for 6 mm hose, has its own seal, only -10 to +60 °C, at most 5 Nm in metal. The aircraft can be colder than -10 °C.

## Material and finish

Aluminium 6061-T6, black anodised type II, 10 to 15 µm, no bead blasting. All sizes apply after anodising. Threads masked.
Nipples of 6061 as machined, not anodised: about 3 Nm (judgement), a thin film of grease on the thread, none in the bore.

| Change | Draft, rev D | Rev A.01 |
|---|---|---|
| Material | Black POM, 38 g | 6061-T6, 72 g |
| H9, H10 on the board | (91, 63.5), (109, 78.5) | (91, 68), (109, 68) |
| Flatness of the bottom | 0.1 | 0.03 |
| M3 screws | 0.2 Nm | 0.4 Nm |

**Demands that can raise the price:** flatness may be 0.05, seat diameter +0.15/0, M3 pattern ±0.15, Ra 3.2 outside the seats.
**The seat depth 1.15 ±0.05 may not be relaxed.** Ready order text: [ORDER_PROMPT.md](airdata/block/ORDER_PROMPT.md).

## Marking on the board

L1 silkscreen, 1.0 high, text centres: `Pstatic` (68.9, 74.6), `TE` (131.1, 74.6), `HOSES` (68.9, 72.9) and (131.1,
72.9). Arrows towards the hose edge at x 68.9 and 131.1, y 71.5 to 68.5. Block's corner marks at x 72.5 and 127.5, y
83.5. **The names must match the engraving on the block, and the arrows must point the way the nipples point.**

## Measure on the first parts

1. Block: seat depth (1.10 to 1.20), seat diameter, M3 pattern, flatness with a ruler and light, no tool marks in the
   seats.
2. Dry fit without rings: all six screws go in by hand. The block lies flat, without light under it.
3. **Which port is which, after every assembly:** a little suction on one port at a time. Only its own sensor may
   fall.
4. Leak: T-piece and syringe, at most 2 kPa, one port at a time, one minute. Watch the other two sensors too. Our
   limit: below 20 Pa a minute at constant temperature (judgement, not from a source). Test with suction and with
   pressure, half the difference is the leak: 1 °C alone changes a closed hose by about 350 Pa.
5. Read the zero of all three before and after the screws are tightened, and again after 24 hours.
6. Open ports, the three differences from cold to warm: freezer, room, 50 °C. No condensation on the sensors.
7. Lamp on the block, board and nipples: no change. Pull each hose while the nipple is held.
8. Block to GND at J1, from a screw head and from a bare port thread: at most 1 ohm (our limit).
9. Check the screws once after a week: washers and board can settle.

Limits for the readings: [MEASUREMENT_REVIEW.md](MEASUREMENT_REVIEW.md).

## Not checked

Vibration, real hoses, rubber at -30 °C (choose an NBR rated for it), compression set over years, moulded part
tolerances of J1, KiCad's 3D models against real parts. The strain numbers come from an own plate
model without copper and solder, not from a finite element program. How well JLCCNC masks G1/8 threads and how flat its parts are.

## Sources

1. [JLCPCB capabilities](https://jlcpcb.com/capabilities/pcb-capabilities), read 2026-12-25
2. [Trelleborg, O-Ring catalogue, June 2024][trelleborg], page = page in the PDF
3. [JLCCNC design guideline](https://jlccnc.com/help/article/CNC-Machining-Design-Guideline)
4. [JLCCNC thread guideline](https://jlccnc.com/help/article/Threaded-Hole-Guideline)
5. Aluminium 6061 and FR4: general values
6. [Festo 3605](https://ftp.festo.com/public/pneumatic/SOFTWARE_SERVICE/DataSheet/EN_US/3605.pdf). Its 13 mm spanner
   size is read from a catalogue table without clear headings
7. Bosch BMP581 and handling documents, JST GH: in [documents/](documents/README.md). ISO 2768-1 class m from tables
   on the web

[trelleborg]: https://www.trelleborg.com/-/media/tss-media-repository/tss_website/pdf-and-other-literature/catalogs/o_ring_gb_en.pdf

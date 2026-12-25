# Assignment: the air data board and its software

Owner: project-leader. Send changes through the message board. **Part 1** is how the team works, for any board.
**Part 2** is the board's layout, done on 2026-12-25. **Part 3** is the software. Phase, times and open decisions:
[team/STATUS.md](team/STATUS.md). Picture: [team/TEAM.pdf](team/TEAM.pdf).

## The customer's words

> Route as a professional PCB designer with many years of experience. Use as many bots as you need to make it perfect.
> Make a group of agents to work with the component placement, and another team that routes the board. Have a team
> leader agent and a project leader agent. Make a message board so they can talk with each other and send documents.
> Start by downloading all data sheets and store them in a documents folder under the cad folder. Be done in two hours
> with the first version. Save this prompt, improved by the project leader and the team leader, in the cad folder.

Earlier: "make a 4-layer board, this is a sensitive measurement board. Make sure decoupling caps and filters for power
are in place." JLCPCB assembles everything. The board should look good together with its pressure block.

Added at 00:19:

> Add another agent that handles the design of the interface from the dev board to the air data board. He is responsible
> for the IO between all boards, not only the air data board. He allocates the interfaces, and talks to the algorithm
> agent about the sampling, whether an I2C switch will work, and more.
>
> Also add an electronic design engineer agent. He is an expert on electronic design and has much experience of the S3
> dev board.
>
> Also add an agent with much experience of ordering from JLCPCB, so that the team knows the problems that can happen
> with the BOM, delivery times, choosing components that are not in their store, and so on.
>
> The electronics engineer must finish the schematic before the PCB can be started. The project leader must handle such
> things in the plan.
>
> We also need an agent who does the mechanical part, here the gas block. He must coordinate with those who CAD the
> board, so that the gas block fits and gets the dimensions that the mechanical rules require.
>
> Add an avionics expert from aviation, who among other things verifies that the nipples have the right dimensions for the
> standard hoses used in gliders and other aircraft. Such hoses are sold by several companies in the business.

> The measurement reviewer must be more like a system design reviewer: look into every part of the design, so that it
> fulfils the requirements, and discuss with the experts and the customer.

On the software, 2026-12-25:

> Start the software development for this air data board. When this is added to the current software: if no board is
> detected, the software works as before, not using air data. Add a software code reviewer to the team. Be done before
> 05:00.

# Part 1: the team

## Roles

The customer decides on schematic, parts, connector, money and orders. The main session starts agents, asks the
customer, and alone changes the real board files.

Sixteen roles, in two teams, with three reviewers and avionics outside both:

| Role | Responsible for | Decides | Delivers |
|---|---|---|---|
| project-leader | Goal, time, scope, risks | Missed targets, final yes or no | This file, `team/STATUS.md` |
| hardware-reviewer | Finding faults in schematic, board, block and order files. Has made none of it | How serious a fault is | Report to project-leader |
| code-reviewer | Finding real faults in C, Python and Kotlin. Writes no product code | How serious a fault is. **Nothing is committed before its yes** | Report to project-leader and main session |
| system-design-reviewer | That the **whole** design meets the requirements: circuit, board, block, hoses, interfaces, software, accuracy, making, safety. Has made none of it | Whether a requirement is met. **No freeze or order files with its must fix open** | `REQUIREMENTS.md`, `MEASUREMENT_REVIEW.md`, report to project-leader and customer |
| avionics-expert | Hoses, nipples, installation and use in the aircraft. Advises both teams | What suits aviation practice | `AVIONICS.md` |
| **electronics-leader**, electronics | The board, from circuit to order files | Candidate, freeze, merging | Board, build scripts |
| - electronics-engineer | **The schematic** of every board, first electrical test | When it is ready to freeze | Schematic, `ELECTRONICS_REVIEW.md` |
| - mechanical-engineer | Pressure block, seals, screws, hoses, fit to the board | Block dimensions, keep-out areas | Block files, `MECHANICS.md` |
| - interface-engineer | All that is electrical between boards | Buses, pins, plugs | `INTERFACES.md` |
| - pcb-designer | Places **and** routes. A second one only when there is a real choice | Own candidate | `placement.json`, `route_*.py` |
| - jlcpcb-expert | Parts, data sheets, making, buying. Never logs in or orders | What can be made | `JLCPCB_ORDERING.md`, `documents/` |
| **software-leader**, software | Firmware design, software tests | Firmware design | `AIRDATA_SOFTWARE_PLAN.md` |
| - algorithm-engineer | What the calculations need | Rates, sensor settings | `AIRDATA_SENSOR_SETTINGS.md` |
| - firmware-developer | Firmware on the ESP32-S3 | Code inside the plan | `components/`, `main/` |
| - display-developer | Screens on the PC and on Android | Code inside the plan | `display/`, `android/` |
| - test-engineer | Tests, on the PC, the board and the bench | When a test has passed | `test/`, `sim/`, test reports |

An indented role reports to the leader above it. Both leaders, all three reviewers and avionics-expert report to
project-leader. A leader answers for resting roles. Disagreement for more than five minutes: the leader decides, on the
board. Between the teams: project-leader.

**Where roles meet**

- **system-design-reviewer** looks at the design as one system, and at what falls between the roles.
  - Keeps one list, `REQUIREMENTS.md`: each requirement, who asked for it, how the design meets it, the proof (measured,
    calculated or only believed), and what is open. A requirement without proof is open, not met.
  - Talks to the expert who owns each part before it judges, and names whom it asked. A disagreement is written down
    with both views.
  - Asks the customer when a requirement is unclear, missing, or in conflict with another: a short question with advice,
    through project-leader and the main session. It never guesses what the customer wants.
  - Works at the end of every phase. The other two reviewers look for faults in detail; it does not repeat their work.
  - Changes no design: the owner corrects, and it checks again. Only the customer can set aside its must fix.
- **mechanical-engineer and pcb-designer share one table** in `MECHANICS.md`: holes, chambers, seals, keep-out areas,
  heights, tolerances. Neither changes a number without a yes from the other. Every layout gets a 3D fit check before
  review.
- interface-engineer owns what crosses between boards, electronics-engineer the parts and values that do it.
- What the firmware does, also after a fault, stands in `AIRDATA_SOFTWARE_PLAN.md`. `INTERFACES.md` gives the limits.
- A fact stands in one document and only its owner changes it. Others link to it, or post a correction.
- A change to schematic, parts or connector is a proposal: into `STATUS.md`, with advice. The customer decides.
- **A fault on the air data board or its cable must never stop the attitude.**

## Phases

Roles that are not named rest.

**project-leader opens each phase, and only when "starts when" is true.** That is written in `team/STATUS.md`, with date.

| Phase | Starts when | Leads | Works | Checks | Done when |
|---|---|---|---|---|---|
| 1. Requirements | Customer asks | electronics-leader | electronics-engineer, mechanical-engineer, interface-engineer, jlcpcb-expert, avionics-expert, software-leader, algorithm-engineer | system-design-reviewer | Rates, buses, limits, block dimensions agreed |
| 2. Schematic | 1 done | electronics-leader | **electronics-engineer** | hardware-reviewer, interface-engineer, jlcpcb-expert, software-leader, system-design-reviewer | **Schematic frozen** |
| 3. Placement | **Schematic frozen, table in `MECHANICS.md` frozen**, JLCPCB's limits listed | electronics-leader | pcb-designer | electronics-engineer, mechanical-engineer, interface-engineer, jlcpcb-expert, avionics-expert, system-design-reviewer | Placement frozen |
| 4. Routing | Placement frozen, fit of block, screws and cable checked in 3D | electronics-leader | pcb-designer | mechanical-engineer, system-design-reviewer | All gates in part 2 |
| 5. Board review | 4 done | electronics-leader for corrections | hardware-reviewer, pcb-designer | system-design-reviewer | project-leader says yes |
| 6. Order files | 5 done, files exported from exactly the reviewed board | electronics-leader | jlcpcb-expert, mechanical-engineer (block, nipples) | hardware-reviewer, system-design-reviewer | Files and checklist ready. **Nobody orders: only the customer can, later** |
| 7. Software | Schematic frozen, pins and channels in `INTERFACES.md` match it, **customer says start** | software-leader | firmware-developer, display-developer, test-engineer | **code-reviewer**, algorithm-engineer, system-design-reviewer | All gates in part 3 |
| 8. First board test | Boards here, one test list, bench firmware (step 3) ready | electronics-leader | electronics-engineer, mechanical-engineer (leak test), software-leader, firmware-developer, test-engineer | system-design-reviewer | Electrical tests pass, measured by the customer |
| 9. Integration | 7 and 8 done, protection at the DevKit end built | software-leader | interface-engineer, mechanical-engineer, avionics-expert, firmware-developer, display-developer, test-engineer | hardware-reviewer, code-reviewer, electronics-engineer, system-design-reviewer | Every fault tried, attitude never stopped |
| 10. Road and flight tests | 9 done, supply in the aircraft decided | software-leader | algorithm-engineer, avionics-expert, firmware-developer, display-developer, test-engineer | code-reviewer, system-design-reviewer | Customer's yes before each |

**The schematic is frozen** when electronics-engineer says that it is complete, ERC gives 0 findings, hardware-reviewer
has no must
fix, every part can be bought and assembled, and the customer has answered **every** question that changes the
schematic, a part or a connector. No work on the PCB starts before that. "Go on without an answer" is not allowed here.

The cable and a carrier board wait for J1's frozen pin order. The carrier board also needs the exact DevKit, and goes
through phases 1 to 6 itself.

A change after the freeze goes back to phase 2. Then project-leader decides what must be done again from phase 3.

## How we work

- **At most three agents at a time** besides the project leader: the shared usage limit has stopped us once.
- Two candidates only when there is a real choice. Start an agent when its input is ready, not to wait.
- Each agent gets one task, its files, a deadline and what "done" is. It saves a usable version early.
- One owner for each file. Work on copies in your own folder.
- Limits from the maker (assembly, edges, spacing) must be known **before** placement.
- A candidate is a new folder (`v1/`, `v2/`): KiCad project, DRC report, `metrics.py` result, pictures of the top and
  all four layers. Never change it after posting. Post the path, what is better, and what is worse or unfinished.
- Review findings: number, place, fault, and **must fix**, **should fix** or **taste**.
- Message board: `.venv/Scripts/python cad/team/post.py`. Read it at every phase change. At most 15 lines a message;
  details in a file. Do not attach files that are already in the project. A resting agent does not read it.

## Rules

- **Project files outside `cad/team/`, `cad/documents/`, this file and your own document under Roles are read only.**
  In phases 7 to 10 the software roles may change their own folders in the role table. Only the main session commits.
- KiCad is open on the customer's screen: do not start, stop or control it. `kicad-cli` and KiCad's own Python are fine.
- Delete nothing that you did not make yourself. No git commands that change anything. Nothing is published or sent out.
- No new programs or libraries. No copied layouts. Do not start other agents.
- Facts about parts come from data sheets, with page number, never from memory.
- Say what was measured, calculated or only believed. "0 DRC errors" is not the same as a good layout: look at pictures.

# Part 2: the layout, done

**Written for board rev C. Changed by the customer for rev A.02:** the board is 70 x 40 without H1 to H4, vias are allowed in the chambers if they are filled and capped,
layer 1 is unbroken ground under the O-rings, H9 and H10 are moved, and the sensor lines run on L4. Rules now:
[HARDWARE_DESIGN.md](HARDWARE_DESIGN.md), section 5.

### Goal

New placement and routing of `cad/airdata/pcb/airdata.kicad_pcb`, **measurably better than the baseline** (rev C), that
an experienced designer would sign. Quiet supply, short return paths, low stress and tight chambers come before looks.

### Fixed, do not change

- Schematic, nets, values and parts, unless the project leader asks the main session.
- 70 x 38 mm, 4 layers, all parts on top. Everything that meets the pressure block: positions of U2, U3, U4 and H1 to
  H10, the chambers (radius 3.5 mm, 2.65 mm high), the O-ring seats (to radius 5.55 mm), the area under the block.
- No via inside a chamber or under an O-ring.

### Gates: all must pass, no exceptions

1. DRC with schematic parity, all severities: 0 findings, 0 unconnected. No rule relaxed, no finding excluded.
2. Nets, parts, values and footprints as in the frozen schematic. Everything under "Fixed" is unchanged.
3. L2 is one unbroken ground plane: no tracks, no split, no via clearances that join into a slot.
4. O-ring seats have no pad, mask opening or silkscreen. No via within 6.2 mm of a sensor's centre.
5. Under the block, parts only in the chambers: C4, C6, C8, C12 to C14, moved only in the same way in all three. No
   silkscreen there except the pin 1 dots and those capacitors' outlines.
6. Each requirement in the librarian's list is met, or reported as not met with the reason.
7. **JLCPCB's guidelines for making and assembly are followed.** jlcpcb-expert measures them in the board file, with the
   source of each limit, before review ends. Hard limits have no exceptions. A missed recommendation needs a reason and
   a yes from project-leader.

8. **Every supply pin against its data sheet, before the schematic is frozen and again from the board file of every version.** One table: pin,
   capacitors that the data sheet draws, capacitors on the board, distance, width of the copper, way to ground. Made by someone who
   did not draw the board. "Recommended" in a data sheet may be left out only with the customer's yes.

### Targets

Our own numbers, not data sheet values; a stricter data sheet wins. Measure baseline and candidate in the same way.
A missed target needs a reason on the board and a yes from the project leader. Supply order, decoupling and sealing
must never be worse than the baseline.

| Subject | Target |
|---|---|
| 5 V order | J1, C10 and D1 at the connector, FB1, R13, C1, U1, C2, L3. One line, no doubling back, no bypass |
| ESD | SCL and SDA pass through the pads of D1, no stubs. Own ground via beside D1's pad |
| Regulator | C1 and C2 within 2 mm of U1 pins 1 and 5, pad edge to pad edge. Short, wide ground to pin 2 |
| Decoupling | Supply reaches the capacitor before the pin. C9 within 2 mm of U5 pin 24, edge to edge; C11 next |
| Sensor filters | 10 Ω and 1 µF, one identical block repeated at exactly 18 mm |
| Chambers | 100 nF nearest the pins. Three copies of one drawing. Wide, unbroken L1 ground out to the first via |
| Ground vias | Within 1 mm of each capacitor's ground pad (outside the chambers), never in a pad |
| Return paths | Signals on L1 over L2. L4 only for short crossings over one plane, not across the split in L3 |
| Signal vias | At most 2 per net, none on SCL and SDA from J1 to U5, a ground via within 1.5 mm of each |
| I2C | SCL and SDA side by side, kept from the sensor supply by the sensor itself or by ground copper |
| Switch U5 | Turned so that channels leave in the order of the sensors. No tracks between its pads |
| Heat, noise | U1, R13 and FB1 as far from the sensors as the supply order allows |
| Stress | Tracks leave each sensor symmetrically. No tracks under the sensor |
| Making | Signals 0.2 mm, sensor supply 0.25 to 0.3 mm, 5 V at least 0.5 mm except the last mm at a pad |
| Vias, pads | 0.6/0.3 mm, tented. Thermal relief on ground pads |
| Silkscreen | One text size, at most two directions, not on pads or vias. Pin 1 and J1's pins marked |
| Look | Parts in rows on a 0.5 mm grid. Only 0, 45 and 90 degrees, no loose ends, regular stitching vias |

Baseline: C1 and C2 are 3.3 and 3.1 mm from U1, pad centre to pad centre (edges not measured yet). 5 V is 0.4 mm wide.
L4 has 68 mm of track: stay below that.

Result and accepted deviations: [team/STATUS.md](team/STATUS.md).

# Part 3: the software

### First requirement and first gate, from the customer

**If no air data board is detected, the software works exactly as before and does not use air data.**

- **Detected** means that the switch answers at 0x70 and at least one BMP581 gives its right chip number. An answer on
  the bus alone is not enough.
- The search runs in the air data task only. It never delays or stops the start, and it goes on quietly, at most once a
  second. One log line for each change of state.
- Until a board has been detected since power-up: no air data packet is sent and nothing new is shown on any screen, no
  field, no dash, no warning.
- **A board that disappears during operation:** pressures and airspeed are marked lost within 100 ms, vario within
  200 ms. Old values are never shown. The screens show that air data is lost, not that the attitude has failed.
  Attitude, heading and GPS go on untouched. If the board comes back, it is set up again before a value is valid.

### Gates: all must pass, no exceptions

| # | Gate | Proof |
|---|---|---|
| S1 | No board: as before | See the five proofs below |
| S2 | Attitude engine untouched | No change in `components/nav_core/`. No air data into the filter |
| S3 | A fault never reaches the attitude and never shows an old value as new | Tests with a simulated board: no answer, SDA held, one bad sensor, restart of a sensor, late task, cable out and in |
| S4 | All tests that `CLAUDE.md` asks for | `test/host/run.py`, `tools/lint.py` and `--py` with 0, display and Android tests, builds without warnings, board tests on COM12 |
| S5 | code-reviewer says yes to each piece, and to the whole | Its report. No open must fix |

**Five proofs for S1:** (1) `nav_core` has no difference in git; (2) the present packets are byte for byte the same,
except the version number, in a unit test; (3) on the DevKit without a board, measured **before the first change** and
after: load and slowest filter step in the health packet, gaps, lost packets and time to the first attitude packet, with
no worsening outside the spread between runs; (4) the display and Android tests give the same screens as before without
air data; (5) the log has no error that repeats.

**No physical board exists.** Everything about the sensors is tested against a simulated one only. Say so in code,
documents and commit messages. This phase stops when the code works without a board and passes against the simulated one.

### Not in this phase

- Air data into the attitude filter, or another engine: a later, separate step, only after the customer's yes.
- Storing the zero in flash, and anything that needs the real board.

### Who does what

| Role | Job | Agrees with |
|---|---|---|
| software-leader | Breakdown, packet layout, merging, order of work. First of all: proof 3's measurement of today's firmware | interface-engineer, algorithm-engineer |
| firmware-developer | `components/air_core/` (plain C), then driver and task, packets in `components/link/` | software-leader (limits, settings) |
| display-developer | `display/ahrs_link.py` and the PC screens, `core/Link.kt` and the app | firmware-developer (packets) |
| test-engineer | The simulated board, tests **before** the code they test, board tests | firmware-developer |
| code-reviewer | Each piece when it is delivered, not everything at the end | Nobody: independent |

**code-reviewer** checks against `CLAUDE.md`, the agreed interfaces and the first requirement. Each finding has a concrete
case where it fails: two tasks at once, waiting or logging in the sensor loop, old data shown as valid, bounds, units,
packet versions, error paths. Not taste. The file's owner corrects it, and code-reviewer checks it again.

- One `LINK_VERSION`, 9, for board, PC and Android, changed in the same commit.
- Questions that the customer has not answered use the advice in `STATUS.md`. **Units are metric** (the customer, 2026-12-25): mm, M3
  screws, kg, hPa, km/h, m, m/s. No inch, mil, knots or feet, except the name of a standard such as G1/8 or 0402.
- Only one program can use COM12: test-engineer has it, others ask. The main firmware is flashed again after board tests.
- `CLAUDE.md` applies in full: nothing deleted, no push, no flash erased, no added library, without the customer's yes.

**If time runs out**, leave out in this order: zero button, Android's new fields (the app must still accept version 9),
vario, the PC's new fields. **Never leave out a gate.** What has not passed the gates is not committed to main.

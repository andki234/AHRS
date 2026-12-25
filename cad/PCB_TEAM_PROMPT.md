# Assignment: design the air data board like a senior PCB team

Owner: project-leader. Send changes through the message board. Part 1, the team, can be used for any board. Part 2 is
this board. Phase, documents and open decisions: [team/STATUS.md](team/STATUS.md). Picture: [team/TEAM.pdf](team/TEAM.pdf).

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

# Part 1: the team

## Roles

The customer decides on schematic, parts, connector, money and orders. The main session starts agents, asks the
customer, and alone changes the real board files.

Fourteen roles, in two teams, with review and avionics outside both. **Three are planned and have not started:**

| Role | Responsible for | Decides | Delivers |
|---|---|---|---|
| project-leader | Goal, time, scope, risks | Missed targets, final yes or no | This file, `team/STATUS.md` |
| reviewer | Finding faults in the work of both teams, code too. Has made none of it | How serious a fault is | Report to project-leader |
| avionics-expert | Hoses, nipples, installation and use in the aircraft. Advises both teams | What suits aviation practice | `AVIONICS.md` |
| **team-leader**, electronics | The board, from circuit to order files | Candidate, freeze, merging | Board, build scripts |
| - electronics-engineer | **The schematic** of every board, first electrical test | When it is ready to freeze | Schematic, `ELECTRONICS_REVIEW.md` |
| - mechanical-engineer | Gas block, seals, screws, hoses, fit to the board | Block dimensions, keep-out areas | Block files, `MECHANICS.md` |
| - interface-lead | All that is electrical between boards | Buses, pins, plugs | `INTERFACES.md` |
| - layout-designer | Places **and** routes. A second one only when there is a real choice | Own candidate | `placement.json`, `route_*.py` |
| - jlcpcb-expert | Parts, data sheets, making, buying. Never logs in or orders | What can be made | `JLCPCB_ORDERING.md`, `documents/` |
| **team-leader-sw**, software | Firmware design, software tests | Firmware design | `AIRDATA_SOFTWARE.md` |
| - algorithm | What the calculations need | Rates, sensor settings | `SAMPLING.md` |
| - firmware-developer, **planned** | Firmware on the ESP32-S3 | Code inside the plan | `components/`, `main/` |
| - display-developer, **planned** | Screens on the PC and on Android | Code inside the plan | `display/`, `android/` |
| - test-engineer, **planned** | Tests, on the PC, the board and the bench | When a test has passed | `test/`, `sim/`, test reports |

An indented role reports to the leader above it. Both leaders, reviewer
and avionics-expert report to project-leader. A leader
answers for resting roles. Disagreement for more than five minutes: the leader decides, on the board. Between the teams:
project-leader.

Tonight's first version was made with more roles: placer-1, placer-2, router-1 and router-2 are now layout-designer, and
librarian is part of jlcpcb-expert.

**Where roles meet**

- **mechanical-engineer and layout-designer share one table** in `MECHANICS.md`: holes, chambers, seals, keep-out areas,
  heights, tolerances. Neither changes a number without a yes from the other. Every layout gets a 3D fit check before
  review.
- interface-lead owns what crosses between boards, electronics-engineer the parts and values that do it.
- What the firmware does, also after a fault, stands in `AIRDATA_SOFTWARE.md`. `INTERFACES.md` gives the limits.
- A fact stands in one document and only its owner changes it. Others link to it, or post a correction.
- A change to schematic, parts or connector is a proposal: into `STATUS.md`, with advice. The customer decides.
- **A fault on the air data board or its cable must never stop the attitude.**

### Software roles, planned

They start in phase 7, **and only when the customer says so**. Steps are those of `AIRDATA_SOFTWARE.md`.

| Role | Job | Needs first | Starts when | Agrees with |
|---|---|---|---|---|
| firmware-developer | `air_core`, driver for TCA9548A and BMP581 on an own I2C controller and task, time stamps, recovery, zero, packets in `components/link/` | Software plan, `INTERFACES.md`, `SAMPLING.md` | Phase 7 opens: step 1 | interface-lead (pins, limits), algorithm (settings) |
| display-developer | Pressures, airspeed, vario, zero button: `display/ahrs_link.py` and the PC screens, then `core/Link.kt` and the app | Packet layout, one new `LINK_VERSION` for all | Packet layout agreed: step 2 | firmware-developer (packets), avionics-expert (units, warnings) |
| test-engineer | `test/host/`, `test/target/`, `sim/`, and the protocols for bench and leaks. Shows a fault with a test **before** it is corrected | Software plan, fault list in `INTERFACES.md` | Phase 7 opens: writes step 1's tests first | team-leader-sw, electronics-engineer and mechanical-engineer (bench) |

- Reviewer reads all C, Python and Kotlin against `CLAUDE.md`, as a fresh agent that has not written any of it.
- `CLAUDE.md` applies in full. Nothing is deleted without the customer's yes, no push, no flash erased, and **the attitude
  engine on the board is not replaced without asking**.
- Only one program can use the dev board. firmware-developer and test-engineer take turns, and the main firmware is
  flashed again after the board tests.

## Phases

Roles that are not named rest.

**project-leader opens each phase, and only when "starts when" is true.** That is written in `team/STATUS.md`, with date.

| Phase | Starts when | Leads | Works | Checks | Done when |
|---|---|---|---|---|---|
| 1. Needs | Customer asks | team-leader | electronics-engineer, mechanical-engineer, interface-lead, jlcpcb-expert, avionics-expert, team-leader-sw, algorithm | | Rates, buses, limits, block dimensions agreed |
| 2. Schematic | 1 done | team-leader | **electronics-engineer** | reviewer, interface-lead, jlcpcb-expert, team-leader-sw | **Schematic frozen** |
| 3. Placement | **Schematic frozen, table in `MECHANICS.md` frozen**, JLCPCB's limits listed | team-leader | layout-designer | electronics-engineer, mechanical-engineer, interface-lead, jlcpcb-expert, avionics-expert | Placement frozen |
| 4. Routing | Placement frozen, fit of block, screws and cable checked in 3D | team-leader | layout-designer | mechanical-engineer | All gates in part 2 |
| 5. Review | 4 done | team-leader for corrections | reviewer, layout-designer | | project-leader says yes |
| 6. Prepare the order | 5 done, files exported from exactly the reviewed board | team-leader | jlcpcb-expert, mechanical-engineer (block, nipples) | reviewer | Files and checklist ready. **Nobody orders: only the customer can, later** |
| 7. Software | Schematic frozen, pins and channels in `INTERFACES.md` match it, **customer says start** | team-leader-sw | firmware-developer, display-developer, test-engineer | reviewer, algorithm | Tests pass, without the board |
| 8. First board | Boards here, one test list, bench firmware (step 3) ready | team-leader | electronics-engineer, mechanical-engineer (leak test), team-leader-sw, firmware-developer, test-engineer | | Electrical tests pass, measured by the customer |
| 9. Integration | 7 and 8 done, protection at the DevKit end built | team-leader-sw | interface-lead, mechanical-engineer, avionics-expert, firmware-developer, display-developer, test-engineer | reviewer, electronics-engineer | Every fault tried, attitude never stopped |
| 10. Car, then flight | 9 done, supply in the aircraft decided | team-leader-sw | algorithm, avionics-expert, firmware-developer, display-developer, test-engineer | | Customer's yes before each |

**The schematic is frozen** when electronics-engineer says that it is complete, ERC gives 0 findings, reviewer has no must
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
  In phases 7 to 10 the software roles may change their own folders in the role table.
- KiCad is open on the customer's screen: do not start, stop or control it. `kicad-cli` and KiCad's own Python are fine.
- Delete nothing that you did not make yourself. No git commands that change anything. Nothing is published or sent out.
- No new programs or libraries. No copied layouts. Do not start other agents.
- Facts about parts come from data sheets, with page number, never from memory.
- Say what was measured, calculated or only believed. "0 DRC errors" is not the same as a good layout: look at pictures.

# Part 2: this board, layout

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

### Files

Work in `team/<role>/` in the session's scratchpad, never in the project. Baseline: `team/base/`.
Merged state and scripts: `team/kit/`, changed only by the team leader.

### Time plan, 2026-12-25

| Until | Who | Result |
|---|---|---|
| 01:03 | project-leader | Done: answers 00:55, schematic signed 00:59 and reviewed 01:02. **Schematic frozen** |
| 01:20 | team-leader | Layout for the frozen schematic, all gates passed |
| 01:32 | reviewer | Review, with pictures of every layer |
| 01:44 | team-leader | One correction round: must fix, then should fix. mechanical-engineer checks the fit if anything moved |
| 01:52 | reviewer, then project-leader | Corrections checked, yes or no |
| 02:00 | Main session | Installs and exports. **First version ready**, 02:09 at the latest |

**If time runs out:** a phase ends on time, with what is there. After the review no new ideas. The best version that passes
all gates wins, even an earlier one, so keep them all. If none passes and beats the baseline, **the baseline stays**.

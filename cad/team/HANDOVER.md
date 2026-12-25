# Handover: what the team did, and where to go on

2026-12-25. For a new session or a new agent that remembers nothing. **Read this file first, then only what your task needs.**
Decisions and open questions: [STATUS.md](STATUS.md). Roles and gates: [../TEAM_PROMPT.md](../TEAM_PROMPT.md).

## Where we are

| Part | State |
|---|---|
| Schematic, board and pressure block **rev A.02** | Finished on paper, approved by hardware-reviewer. Fits the wall of a box that is designed later. What remains before an order: [STATUS.md](STATUS.md). **Nothing is ordered, built or measured** |
| Software for the air data board | Started 01:43, stopped 01:49 by the usage limit. Partly written, **not reviewed, not committed, not flashed** |
| The project folder now | **PC display is at version 9 and does not work with the ESP32-S3's version 8** until new firmware is flashed. Commit 3c5ae72 has a display that works |
| Firmware on the ESP32-S3 | The old one, `LINK_VERSION` 8. Works with the phone app that is installed |

## Rules that must survive

- **Without an air data board the software works exactly as before** and does not use air data. The customer's first requirement.
- No air data into the attitude filter without the customer's yes. No real board exists: say "simulated board" in every result.
- Ask before deleting project files, pushing and ordering. Nothing is physically ordered.
- code-reviewer says yes before code is committed. Only the main session flashes and uses COM12.
- **New firmware and new phone app are installed together, when the customer is awake.** With version 9 the old app shows no
  horizon. After night tests, put the old firmware back.

## Go on with the software

Plan, packet, functions, tests and the 12 accepted corrections: [SOFTWARE_BREAKDOWN.md](SOFTWARE_BREAKDOWN.md).
Next: firmware-developer finishes piece 1 (headers), code-reviewer checks it, then pieces 3 to 7, tests 5 and 11, screens 8 to 10.
**To save tokens:** at most two agents at a time, new agents with this file instead of old ones with long memories, and one piece
for each task.

### firmware-developer

- `link.h` is finished: version 9, `LINK_AIR` 60 bytes, `LINK_AIR_ZERO`.
- The three headers (`air_calc.h`, `air_bus.h`, `air_bmp581.h`) are written, but **none of the 12 corrections is in them**.
- `air_calc.c` is a first version, never run. `air_bus.c` and `air_bmp581.c` are empty functions. `main/` and `ahrs_task/` are not touched,
  so nothing calls the new code.
- `idf.py build` passed, but probably **without compiling the new files**. Lint fails on them: headers not found. Try `idf.py reconfigure`
  and look for `air_calc.c` in `build/compile_commands.json`.
- **From the measurement review:** `air_calc.c` works out the shown IAS from single 50 Hz pairs. Filter the pressure difference (about
  0.3 s) before the square root. More: [MEASUREMENT_REVIEW.md](../MEASUREMENT_REVIEW.md), findings 2 to 5.
- Next: corrections 1 to 6 into the headers, get the files compiled, lint to 0, then review of piece 1.
- Decisions, plan for the rest and facts with page and line: `files/keep/firmware-developer/notes.md`.

### test-engineer

- `test/target/no_board.py` is written: it measures the firmware and compares old with new. Tried on a simulated serial port, **never on
  COM12**, and not reviewed. It cannot see over USB that the search ran.
- Results of commit 3c5ae72 from the PC are saved: `sim/run.py`, `regress.py`, host tests (1533 checks, 0 failed), the seven old packets.
- Next: three runs on the ESP32-S3 with the old firmware, **before** new firmware is flashed. Then pieces 5 and 11, not started.
- Run the simulator twice in the old version before calling a difference a fault: it is not checked that two runs are equal.
- Details: `files/keep/test-engineer/notes.md`.

### display-developer

- Piece 2 is written: version 9 and `LINK_AIR` in `display/ahrs_link.py` and `android/.../core/Link.kt`, with tests. Nothing is drawn
  yet, both displays ignore the packet.
- Checked by the developer: `test_display.py` 52, `test_calibrate.py` 8, `android/test/run.py` 6 flights, `assembleDebug lintDebug`,
  ruff 0, and 93 PC pictures and alarms equal to those from before.
- Next: compare the bytes with `link.h`. Then piece 8 (IAS and VARIO in three styles, `AIR DATA LOST`, nothing before the first
  packet, `---` after 0.5 s), then 9 and 10. The READMEs do not mention version 9 yet.
- Pictures from before: `files/keep/display-developer/`; `pictures.py display NEW`, then `compare.py base NEW`.
- No Android pictures from before: the emulator ended by itself at start. Use only `emulator-5554`, **never the customer's phone**.

### code-reviewer

- Read the breakdown and approved it with 12 corrections. The 60-byte packet, the sensor registers and the claims about the I2C
  driver are right. By reading only. **No code has been reviewed yet.**

## What the others did

**To change the hardware, start with [HARDWARE_DESIGN.md](../HARDWARE_DESIGN.md):** pinouts, values with reasons, board rules, limits.

| Role | Work | Written in |
|---|---|---|
| project-leader | Phases, gates, renames; approved the board | [TEAM_PROMPT.md](../TEAM_PROMPT.md), [STATUS.md](STATUS.md) |
| electronics-leader, pcb-designers | Layout rev A.01: flat ground under the O-rings, sensor lines on layer 4, all vias filled | [../airdata/pcb/](../airdata/pcb/), `files/keep/rev-a01/layout/RESULT.md` |
| electronics-engineer | Reviewed the schematic. Found that a short circuit in the 5 V cable stops the ESP32-S3 | [ELECTRONICS_REVIEW.md](../ELECTRONICS_REVIEW.md) |
| interface-engineer | Pins, buses, cables, power, faults | [INTERFACES.md](../INTERFACES.md) |
| algorithm-engineer | 50 Hz, 8x pressure oversampling, 0.30 Pa noise, one channel at a time | [AIRDATA_SENSOR_SETTINGS.md](../AIRDATA_SENSOR_SETTINGS.md) |
| mechanical-engineer | Block rev A.01 of aluminium, fits one way only | [MECHANICS.md](../MECHANICS.md) |
| system-design-reviewer | Error budget, bench tests: board and block may be ordered | [MEASUREMENT_REVIEW.md](../MEASUREMENT_REVIEW.md) |
| avionics-expert | 5 mm hose fits. Port order is mirrored against LXNAV unless the board sits above the block | [AVIONICS.md](../AVIONICS.md) |
| jlcpcb-expert | Limits, ordering, panel 70 x 96 mm that is not drawn yet | [JLCPCB_ORDERING.md](../JLCPCB_ORDERING.md) |
| hardware-reviewer | Compared schematic and board pin by pin, also rev A.01: may be installed | [STATUS.md](STATUS.md) |
| software-leader | Firmware plan and work breakdown | [AIRDATA_SOFTWARE_PLAN.md](../AIRDATA_SOFTWARE_PLAN.md), [SOFTWARE_BREAKDOWN.md](SOFTWARE_BREAKDOWN.md) |

## Traps already found

- A copper gap in `airdata.kicad_dru` replaces the 0.20 mm of the board. DRC does not notice. Keep only text rules there.
- KiCad must be closed before the board files are changed: ask, and look for `~*.lck`.
- KiCad's 3D view hides parts that are left out of the position file. That is why the block is no longer left out.
- ESP-IDF v6.1.1 is in `C:/esp/v6.1.1/esp-idf`; an older version is also on the computer. The I2C driver gives the same error for no answer and
  timeout, and never reports that a bus clear is done.
- easyeda.com forbids automatic agents: do not use it.

## Local files, not in git

`cad/team/BOARD.md` (all messages) and `cad/team/files/`. In `files/keep/`: results of tests from before the change, layout scripts, pictures and
**the old firmware** (`fw-baseline/`), also possible to build from commit 3c5ae72. The session's scratchpad may disappear.

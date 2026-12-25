# Handover: where to go on

2026-12-25. For a new session or agent that remembers nothing. **Read this first, then only what the task needs.**
Decisions: [STATUS.md](STATUS.md). How we work: [../TEAM_PROMPT.md](../TEAM_PROMPT.md).

## Where we are

| Part | State |
|---|---|
| Schematic, board, block **rev A.02** | Finished on paper, except "board under the block" (STATUS row 16). **Nothing is ordered, built or measured** |
| 3D print of block with nipples in one piece | Drawn, for the bench only. Not printed |
| Software for the air data board | Partly written. **Not reviewed, not committed, not flashed** |
| Firmware on the ESP32-S3 | The old one, `LINK_VERSION` 8. Works with the installed phone app |
| PC display in the folder | **Version 9: does not work with the ESP32-S3** until new firmware is flashed. Commit 3c5ae72 has a display that works |

## Rules for the software

- **Without an air data board everything works exactly as before.** Proofs N1 to N8: [SOFTWARE_BREAKDOWN.md](SOFTWARE_BREAKDOWN.md), section 5.
- No air data into the attitude filter. No real board exists: say "simulated board" in every result.
- Main session only: COM12, flashing, commits. Nothing is committed before a reviewer's yes.
- **New firmware and new phone app are installed together, when the customer is there.** With version 9 the old app shows no horizon. After
  tests with new firmware, put the old one back.
- One agent and one piece at a time, at most two. Build, test, review, commit, then the next.

## Next steps

Pieces, packet, functions and the 12 accepted corrections: [SOFTWARE_BREAKDOWN.md](SOFTWARE_BREAKDOWN.md).

1. Main session: three runs of `test/target/no_board.py` on the ESP32-S3 with the old firmware, **before** new firmware is flashed.
2. `developer`: piece 1. Corrections 1 to 6 into the headers, new files really compiled, lint 0. Then `reviewer`.
3. Compare the packet bytes in the displays with `link.h`, then review piece 2.
4. Pieces 3 to 7 with the tests of 5 and 11, then the screens 8 to 10.

## State of the files

**Firmware**

- `link.h` is written: version 9, `LINK_AIR` 60 bytes, `LINK_AIR_ZERO`.
- The three headers (`air_calc.h`, `air_bus.h`, `air_bmp581.h`) are written, but **none of the 12 corrections is in them**.
- `air_calc.c` is a first version, never run. `air_bus.c` and `air_bmp581.c` are empty functions. `main/` and `ahrs_task/` are not
  touched, so nothing calls the new code.
- `idf.py build` passed, but probably **without compiling the new files**. Lint fails on them: headers not found. Try `idf.py reconfigure`
  and look for `air_calc.c` in `build/compile_commands.json`.
- `air_calc.c` works out the shown IAS from single 50 Hz pairs. Filter the pressure difference (about 0.3 s) before the square root. More:
  [MEASUREMENT_REVIEW.md](../MEASUREMENT_REVIEW.md), findings 2 to 5.
- Decisions and facts with page and line: `files/keep/firmware-developer/notes.md`.

**Tests**

- `test/target/no_board.py` is written: measures the firmware and compares old with new. Tried on a simulated serial port, **never on COM12**,
  not reviewed. It cannot see over USB that the search ran.
- Results of commit 3c5ae72 on the PC are saved: `sim/run.py`, `regress.py`, host tests (1533 checks, 0 failed), the seven old packets.
- Run the simulator twice in the old version before calling a difference a fault: it is not checked that two runs are equal.
- One hour on the ESP32-S3 without a board is planned and not done. Details: `files/keep/test-engineer/notes.md`.

**Displays**

- Piece 2 is written: version 9 and `LINK_AIR` in `display/ahrs_link.py` and `android/.../core/Link.kt`, with tests. Nothing is drawn yet, both
  displays ignore the packet.
- Checked by its author only: `test_display.py` 52, `test_calibrate.py` 8, `android/test/run.py` 6 flights, `assembleDebug lintDebug`, ruff 1 (`android/test/run.py:110`, 124 characters), and
  93 PC pictures and alarms equal to those from before.
- Piece 8: IAS and VARIO in three styles, `AIR DATA LOST`, nothing before the first packet, `---` after 0.5 s. READMEs do not mention version 9.
- Pictures from before: `files/keep/display-developer/`; `pictures.py display NEW`, then `compare.py base NEW`.
- No Android pictures from before: the emulator ended by itself at start. Use only `emulator-5554`, **never the customer's phone**.

## Hardware

Start with [HARDWARE_DESIGN.md](../HARDWARE_DESIGN.md): pinouts, values with reasons, board rules, limits. After any change:
`.venv/Scripts/python cad/check.py`. It fails today on the two old Word documents.

## Traps already found

- A copper gap in `airdata.kicad_dru` replaces the 0.20 mm of the board, and DRC does not notice. Keep only text rules there.
- KiCad must be closed before board files change: ask, and look for `~*.lck`.
- KiCad's 3D view hides parts that are left out of the position file. The block must therefore stay in it.
- A STEP file has no threads: what is sent to a maker must carry everything, or be printed as one piece.
- ESP-IDF v6.1.1 is in `C:/esp/v6.1.1/esp-idf`; an older version is also on the computer. The I2C driver gives the same error for no answer and timeout,
  and never reports that a bus clear is done.
- easyeda.com forbids automatic agents: do not use it.

## Local files, not in git

`cad/team/BOARD.md` (retired message board) and `cad/team/files/`. In `files/keep/`: results from before the change, layout scripts, pictures, the generator
of TEAM.pdf (`org.py`) and **the old firmware** (`fw-baseline/`), also possible to build from commit 3c5ae72.

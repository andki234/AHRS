# CLAUDE.md: ahs

AHRS/INS for an experimental aircraft. **Never a primary flight reference.**
Hardware: ESP32-S3 DevKit, Adafruit LSM6DSOX + LIS3MDL board, display program on a PC over USB. GPS (u-blox EVK-F10N) comes next.

- Plan, wiring and milestones: [PLAN.md](PLAN.md). Simulator and how to read its results: [sim/README.md](sim/README.md).
- Check the data sheets before making hardware claims; quote pin numbers and values from them.

## Never delete project files without asking

- **Do not delete any file that belongs to the project before the user has said yes to that specific deletion.** Name the files and why. This also applies to files Claude created, files not yet in git, and recordings.
- **Temporary files may be deleted without asking**: files Claude made for a test run or a trial, in the scratchpad, `sim/out/`, `build/` or `__pycache__/`. Look at what is there first. If it is unclear whether a file is temporary, ask.
- Also ask before anything that loses project content in another way: `rm`, `Remove-Item`, `git rm`, `git clean`, `git reset --hard`, `git checkout`/`git restore` over uncommitted changes, moving a file over another one, erasing the board's flash (it holds the calibration), and clearing the display's saved settings.
- Permission for one deletion is not permission for the next.
- Normal edits of project files, and build tools that replace their own output, are fine.
- Subagents follow the same rule. Say so in their instructions.

## Build environment

- ESP-IDF **v6.1.1**, target `esp32s3`, board on **COM12**. Only one program can use the port: close the display before flashing.
- Activate in PowerShell with `. C:\Espressif\tools\Microsoft.v6.1.1.PowerShell_profile.ps1`. `export.ps1` does not work.
- Build and flash: `python "$env:IDF_PATH\tools\idf.py" -p COM12 flash`.
- PC Python is `.venv/Scripts/python`. C code for the PC is compiled with `sim/hostcc.py` (Zig).
- Display: `.venv/Scripts/python display/ahrs_display.py COM12`.

## Language and licence

- Code, comments, documents and commit messages are in **English**.
- Licence **GPL-3.0-or-later**. Every new source file starts with an SPDX line.
- Code from other projects only if its licence allows it, with the source named in the file header.

## C coding style (ESP-IDF style)

- C17, 4-space indent, no tabs, max about 120 columns. Braces on the same line for control statements and on a new line for functions.
- `snake_case`; macros and constants in `UPPER_SNAKE_CASE`. Public symbols start with the module name (`imu_read()`, `calib_t`). Internal functions and variables are `static`.
- One component per module in `components/<name>/`, public API in `include/`.
- Fixed-width types for protocol and register data, `size_t` for lengths. State the unit in a name or comment (`rate_hz`, `// rad/s`).
- Functions that can fail return `esp_err_t`, or `bool`/an enum in portable code. Never ignore a return value; if it really does not matter, write `(void)` and why.
- `ESP_ERROR_CHECK` only where failure should restart the board, normally at start-up. Log with `ESP_LOGx(TAG, ...)`, not `printf`.
- Keep functions short. Comment *why*, not *what*. Do not reformat unrelated code.
- Warnings are errors: `-Wall -Wextra -Werror`. Do not silence a warning, or a lint finding (`// NOLINT(rule): reason`), without a comment that explains it.

## Python coding style

- PEP 8, 4-space indent, max about 120 columns, a module docstring that says how to run the file.
- Prefer the standard library. Calculations stay separate from drawing, so they can be tested.

## Flight-related code

- `components/nav_core/` is **plain C without ESP-IDF includes**, so the same code runs on the board and in the simulator. `float` in the fast path, no heap.
- Body axes: X forward, Y right, Z down. Navigation axes: north, east, down. Sensor board: X right, Y forward, Z up.
- **Never show a wrong attitude as valid.** When in doubt, report a larger uncertainty or `FAIL`.
- No heap allocation and no waiting in the sensor loop. Long-running tasks feed the task watchdog.
- Bounds-check buffers, and validate everything received over USB or from a sensor.
- A change of the USB packets needs a new `LINK_VERSION`, and `display/ahrs_link.py` must follow.

## Testing

Run what the change affects, and report failures and skipped steps with the output.

| Changed | Run |
|---|---|
| `nav_core` | `sim/run.py`, `sim/attack/regress.py`, then the board tests |
| Other firmware | Build without warnings, then the board tests |
| Any C code | `tools/lint.py` (clang-tidy, rules in `.clang-tidy`); it must report 0 findings |
| Any Python code | `tools/lint.py --py` (ruff, rules in `ruff.toml`); it must report 0 findings |
| `display/` | `display/test_display.py`, `display/test_calibrate.py`, and look at a picture (`--shot`) |

- Board tests: `python test\target\run.py COM12` in the ESP-IDF environment. They replace the firmware: **flash the main project again afterwards.**
- Add a test that shows a bug before fixing it.
- `sim/run.py --final` uses unseen flights. Never tune against it.
- The simulator is not flight proof. Say whether a result comes from the simulator, the bench, a car or a flight.

## May do / must ask

- **May**: build, test, flash the board, and commit verified changes locally.
- **Must ask first**: deleting project files (see above), adding third-party dependencies, pushing to a remote, and replacing the attitude engine on the board.
- Commits: imperative summary line, body that explains why, one logical change each.

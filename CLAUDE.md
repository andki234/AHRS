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

## C coding style (ESP-IDF)

Follow [Espressif's style guide](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/contribute/style-guide.html). `components/nav_core/` and `sim/` are plain C: there the rules about ESP-IDF functions (`esp_err_t`, `ESP_*`) do not apply.

- **Formatting**: C17, 4-space indent, no tabs, max 120 columns. One space after `if`, `for`, `while` and `switch`. Braces on the same line for control statements and on a new line for functions. Do not reformat unrelated code.
- **Naming**:
  - `snake_case` for functions, variables and files. Public symbols start with the module name (`imu_read()`).
  - `snake_case_t` for `typedef`, `struct` and `enum` types (`calib_t`).
  - `UPPER_SNAKE_CASE` for macros, constants and `enum` values. Public ones start with the module name (`LINK_RAW`).
- **Modules**: one component per module in `components/<name>/`, public API in `include/`. Internal functions and variables are `static`.
- **Headers**: `#pragma once` at the top, and `extern "C"` around the C declarations so that C++ can use them.
- **Types**: fixed-width types for protocol and register data, `size_t` for lengths. State the unit in a name or comment (`rate_hz`, `// rad/s`).
- **Logging**: `ESP_LOGE`, `ESP_LOGW`, `ESP_LOGI` and `ESP_LOGD` with `static const char *TAG = "...";` in each file. Never `printf`, except for the results of the board tests, which `test/target/run.py` reads.
- **Error handling**:
  - Start-up and driver functions return `esp_err_t`. Portable code returns `bool` or an enum.
  - `ESP_RETURN_ON_ERROR()` (`esp_check.h`) passes an error on. `ESP_ERROR_CHECK()` only where failure should restart the board, normally at start-up.
  - Never ignore a return value; if it really does not matter, write `(void)` and why.
- **Functions and comments**: keep functions short. Comment *why*, not *what*.
- **Warnings are errors**: `-Wall -Wextra -Werror`. Do not silence a warning, or a lint finding (`// NOLINT(rule): reason`), without a comment that explains it.

## FreeRTOS and embedded rules

- **No blocking**: never busy-wait. Use `vTaskDelay(pdMS_TO_TICKS(ms))`, not raw ticks or `portTICK_PERIOD_MS`.
- **ISRs**: keep them minimal. Mark functions and shared data with `IRAM_ATTR`/`DRAM_ATTR` where needed. Call only the `...FromISR()` variants of FreeRTOS functions.
- **Memory**: avoid `malloc`/`calloc` after start-up. Prefer static allocation (`xTaskCreateStatic`, static buffers), so the heap cannot fragment.
- **Thread safety**: protect shared resources and global state with a mutex (`SemaphoreHandle_t`) or a queue (`QueueHandle_t`). State that only one task uses needs none; a task notification is enough to signal that something is done.

## CMake and components

- Register every new `.c` file in the component's `CMakeLists.txt`: `idf_component_register(SRCS ... INCLUDE_DIRS ...)`.
- Declare dependencies explicitly: `REQUIRES` when a public header needs them, `PRIV_REQUIRES` when only `.c` files do.
- Do not change `sdkconfig` directly. Put default values in `sdkconfig.defaults`.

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

- Always run `idf.py build` after a change to the firmware. It must compile without warnings (`-Werror`).
- If the build does not find a header, check `REQUIRES`/`PRIV_REQUIRES` in `CMakeLists.txt`.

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

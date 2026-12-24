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

Follow [Espressif's style guide](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/contribute/style-guide.html). `components/nav_core/` and `sim/` are plain C: there the rules about ESP-IDF functions (`esp_err_t`, `ESP_*`) do not apply, and programs in `sim/` may use `printf`.

- **Check the API first**: look up functions, struct fields and Kconfig names in the headers under `$env:IDF_PATH`. Never write them from memory.
- **Formatting**: C17 in `components/nav_core/` and `sim/`; other firmware uses ESP-IDF's default, gnu23. 4-space indent, no tabs, no trailing whitespace, LF line endings, max 120 columns. One space after `if`, `for`, `while` and `switch`. Always use braces: on the same line for control statements and on a new line for functions. Do not reformat unrelated code.
- **Naming**:
  - `snake_case` for functions, variables and files. Public symbols start with the module name (`imu_read()`). File-level static variables start with `s_`.
  - `snake_case_t` for `typedef`, `struct` and `enum` types (`calib_t`).
  - `UPPER_SNAKE_CASE` for macros, constants and `enum` values. Public ones start with the module name (`LINK_RAW`).
- **Modules**: one component per module in `components/<name>/`, public API in `include/`. Internal functions and variables are `static`. `main/` only initialises and connects modules.
- **Headers**: `#pragma once` at the top, then includes, then `extern "C"` around the C declarations so that C++ can use them. Include what you use, in this order: C standard, POSIX, common IDF, other components, own public, own private.
- **Types**: fixed-width types for protocol and register data, `size_t` for lengths, `const` where possible. State the unit in a name or comment (`rate_hz`, `// rad/s`). Print fixed-width types with `PRIu32` etc. and `size_t` with `%zu`.
- **Safe C**:
  - Initialise every variable. Use designated initialisers for config structs.
  - `snprintf`, never `sprintf`, `strcpy` or `strcat`. Check for truncation.
  - No recursion, no VLAs, no large local arrays. Large tables are `static const`, so they stay in flash.
  - Check lengths for overflow before arithmetic. Decode packets byte by byte; do not cast a buffer to a struct.
  - `float` with the `f` suffix (`1.5f`, `sinf()`). `double` is emulated in software on the S3 and slow.
  - `volatile` is not synchronisation. Use an RTOS object, a spinlock or `stdatomic.h`.
- **Logging**: `ESP_LOGE`, `ESP_LOGW`, `ESP_LOGI` and `ESP_LOGD` with `static const char *TAG = "...";` in each file. Never `printf`, except for the results of the board tests, which `test/target/run.py` reads, and in `sim/`. No logging in the sensor loop at its full rate. Log an error once, where it is handled.
- **Error handling**:
  - Start-up and driver functions return `esp_err_t`. Portable code returns `bool`, an enum, or a length.
  - `ESP_RETURN_ON_ERROR()` (`esp_check.h`) **logs** and passes an error on. Use a plain `return err;` where the caller logs, or where the call is made at the loop rate. Use `ESP_GOTO_ON_ERROR()` when something must be cleaned up (needs a local `esp_err_t ret`). `ESP_ERROR_CHECK()` only where failure should restart the board, normally at start-up.
  - `assert()` only for programming errors, never for input or hardware faults, and never with side effects: the expression may be compiled out.
  - FreeRTOS returns `pdPASS`/`pdTRUE` or a handle, not `esp_err_t`. Check those too.
  - A failed init releases what it created, in reverse order.
  - Never ignore a return value; if it really does not matter, write `(void)` and why.
- **Functions and comments**: keep functions short. Comment *why*, not *what*. No commented-out code. Public functions state whether they block and whether an ISR may call them.
- **Warnings are errors**: `-Wall -Wextra -Werror`. Do not silence a warning, or a lint finding (`// NOLINT(rule): reason`), without a comment that explains it.

## FreeRTOS

ESP-IDF runs an SMP version of FreeRTOS: two tasks can run **at the same time**, one per core. A high priority does not protect shared data.

**Tasks**
- Stack size is in **bytes**, not words. Stack, priority and core are named constants.
- Prefer `xTaskCreateStaticPinnedToCore()`. Create tasks at start-up and let them live; no task per event.
- Every task loop blocks on something: queue, notification, semaphore or delay. Never busy-wait. `taskYIELD()` does not let lower priorities run.
- A task function never returns. It ends with `vTaskDelete(NULL)`. Do not delete a task from another task; ask it to stop.
- Never pass a pointer to a local variable as the task argument if the caller may return first.
- Measure `uxTaskGetStackHighWaterMark()` (bytes) under the worst load and keep at least 25 % free. Keep the stack overflow check on.

**Priorities and cores**
- 0–24, higher number runs first. Choose by deadline. Stay at 17 or below unless a comment explains why.
- System tasks: main 1, event loop 20, `esp_timer` 22. By default all three are on core 0. Put the sensor and attitude work on core 1.
- A task that uses `float` is pinned automatically to the core it happens to run on. Pin it explicitly instead.
- An ISR runs on the core that registered it. Install the driver from a task on the right core.

**Time**
- `pdMS_TO_TICKS(ms)`, never raw ticks or `portTICK_PERIOD_MS`. At a 100 Hz tick, `pdMS_TO_TICKS(5)` is **0** and does not wait. Check `CONFIG_FREERTOS_HZ`.
- Periodic work uses `xTaskDelayUntil()`; `vTaskDelay()` drifts. For a sensor, prefer its data-ready interrupt.
- Take `dt` from `esp_timer_get_time()` (int64, µs), stamped as close to the sample as possible. Never assume the nominal rate.
- Timer callbacks are short and never block. They hand work to a task.

**Which mechanism**

| Need | Use |
|---|---|
| Pass data between tasks | Queue |
| Only the newest value matters | Queue of length 1 with `xQueueOverwrite()` |
| Wake one task, also from an ISR | Task notification |
| Protect a resource between tasks | Mutex |
| Data shared with an ISR, or a very short copy | Spinlock (`portMUX_TYPE`) |
| Wait for several conditions | Event group |
| Byte stream, one writer and one reader | Stream buffer |
| Single flag or counter | `stdatomic.h` |

**Shared data**
- Best: one task owns the data and others get copies through a queue. State that only one task uses needs no lock.
- Attitude, its uncertainty and its status are published together as one struct, never field by field, so a reader cannot mix two samples.
- Mutex for mutual exclusion; a binary semaphore has no priority inheritance and is only for signalling. Never use a mutex in an ISR.
- Hold a lock briefly: no I/O, logging or waiting. Release it on every path. Take several locks always in the same order.
- `vTaskSuspendAll()` and disabling interrupts only affect the current core. They are **not** mutual exclusion.
- Critical sections (`taskENTER_CRITICAL(&s_lock)`, `_ISR` in an ISR) only copy data in or out: no FreeRTOS calls, logging or waiting inside.
- Waits have a finite timeout that is handled. `portMAX_DELAY` only where waiting forever is right.
- Decide what happens when a queue is full. Never drop data silently: count it.

**Watchdog**
- A task watchdog timeout means a task does not yield. Fix that; do not raise the timeout.
- Critical tasks register with `esp_task_wdt_add(NULL)` and call `esp_task_wdt_reset()` in their own main loop, never from a timer.
- By default a timeout only prints a warning. Whether it should restart the board (`CONFIG_ESP_TASK_WDT_PANIC`) is a safety decision: ask.

## Interrupts, memory and flash

- **ISRs**: read or acknowledge, wake a task, leave. Only `...FromISR()` functions, then `portYIELD_FROM_ISR(woken)`.
- **Never in an ISR**: waiting, heap, `printf`, `ESP_LOGx`, mutex, `float`, flash or NVS.
- **IRAM**: an ISR registered with `ESP_INTR_FLAG_IRAM` needs `IRAM_ATTR`, its constants `DRAM_ATTR`, and **everything it calls** in internal RAM too. Otherwise it crashes during a flash write. Without that need, leave the flag out.
- From v6.0 most FreeRTOS functions are in flash. Check those called from an IRAM ISR; `CONFIG_FREERTOS_IN_IRAM` moves them back.
- **Memory**: no `malloc`/`calloc` after start-up. Prefer static allocation (`xTaskCreateStatic`, static buffers), so the heap cannot fragment. Exception: NVS allocates a handle while a calibration is saved, on the ground.
- DMA buffers: `heap_caps_malloc(size, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL)` at start-up, never on the stack.
- If the board has PSRAM: only for large, slow data. Never for ISR data, DMA descriptors, spinlocks or the sensor loop.
- **Flash writes** (NVS, calibration) normally stop other code on **both** cores, including the sensor loop. Never write while the attitude is in use. Write only changed values, and check `nvs_commit()`.
- Never erase NVS automatically on an error: it holds the calibration. Report the error.

## ESP32-S3 pins and drivers

- GPIO22–25 do not exist. GPIO26–32 belong to flash/PSRAM. GPIO33–37 are taken too on modules with octal flash or PSRAM. **This board has octal flash**, so do not use them.
- GPIO19/20 are USB; using them as GPIO disables USB-JTAG. GPIO43/44 are UART0.
- GPIO0, 3, 45 and 46 are strapping pins: external circuits must not change their level at reset.
- The pins are 3.3 V and not 5 V tolerant. GPIO47/48 may follow this board's 1.8 V flash supply: do not use them.
- New drivers only: `driver/i2c_master.h`, `driver/gptimer.h`, `esp_adc/adc_oneshot.h`. `driver/i2c.h` is deprecated and goes away in v7.0; `driver/timer.h` and `driver/adc.h` are already gone.
- Depend on the specific driver component (`esp_driver_i2c`, `esp_driver_gpio`, ...), not on `driver`.
- Every bus transfer has a finite timeout. A missing, hung or stale sensor must lead to larger uncertainty or `FAIL`, never to old data shown as new.
- Never burn eFuses, or enable Secure Boot or flash encryption, without asking. It cannot be undone.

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
- No heap allocation and no unbounded waiting in the sensor loop: every wait has a time limit, and the worst case is known. Long-running tasks feed the task watchdog.
- Bounds-check buffers, and validate everything received over USB or from a sensor.
- A change of the USB packets needs a new `LINK_VERSION`, and `display/ahrs_link.py` and `android/` (`core/Link.kt`) must follow.

## Testing

Run what the change affects, and report failures and skipped steps with the output.

- Always run `idf.py build` after a change to the firmware. It must compile without warnings (`-Werror`).
- If the build does not find a header, check `REQUIRES`/`PRIV_REQUIRES` in `CMakeLists.txt`.

| Changed | Run |
|---|---|
| `nav_core` | `sim/run.py`, `sim/attack/regress.py`, then the board tests |
| Other firmware | Build without warnings, then the board tests |
| `link`, `calib`, `nav_core` | `test/host/run.py`: the unit tests on the PC, and C against `ahrs_link.py` |
| Any C code | `tools/lint.py` (clang-tidy, rules in `.clang-tidy`); it must report 0 findings |
| Any Python code | `tools/lint.py --py` (ruff, rules in `ruff.toml`); it must report 0 findings |
| `display/` | `display/test_display.py`, `display/test_calibrate.py`, and look at a picture (`--shot`) |
| `android/`, or `display/` files it follows | `android/test/run.py`, `gradlew assembleDebug lintDebug` |

- Board tests: `python test\target\run.py COM12` in the ESP-IDF environment. They replace the firmware: **flash the main project again afterwards.**
- Add a test that shows a bug before fixing it.
- `sim/run.py` fails only when a flight crashes or is missing. **Read its table**: large errors do not give an exit code. `regress.py` has limits.
- `sim/run.py --final` uses unseen flights. Never tune against it.
- The simulator is not flight proof. Say whether a result comes from the simulator, the bench, a car or a flight.

## May do / must ask

- **May**: build, test, flash the board, and commit verified changes locally.
- **Must ask first**: deleting project files (see above), adding third-party dependencies, pushing to a remote, and replacing the attitude engine on the board.
- Commits: imperative summary line, body that explains why, one logical change each.

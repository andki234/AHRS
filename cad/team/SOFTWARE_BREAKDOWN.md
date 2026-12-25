# Software for the air data board: work breakdown

**Read first:** the 12 corrections at the end apply and go before the text. The files in `components/air_data/include/` go before the headers shown here.
"Question" answers: see [HANDOVER.md](HANDOVER.md). The times are from the night of 2026-12-25 and no longer apply.


Written 2026-12-25. Based on cad/AIRDATA_SOFTWARE_PLAN.md (PLAN), cad/AIRDATA_SENSOR_SETTINGS.md (SET),
cad/INTERFACES.md and the code of commit 3c5ae72. Where this file differs from PLAN, this file applies.
[S] = read in the source (ESP-IDF v6.1.1 or ours). Nothing here is run or tested yet.

**RULE 0: no board detected = the software works as before and does not use air data.** Never cut, always proved.
Rules for all: CLAUDE.md, own code, no new dependencies, delete no project file, no commit before a reviewer's yes.
Only the main session flashes or opens COM12.

## 1. Detection

**Search only at start: every 250 ms for 5 s. Not found: the task deletes itself.** From then on the program is the
old one, plus one empty queue read each 5 ms in the sensor loop. No packet, no warning, one line in the UART0 log.
A board plugged in later is found after a restart (question 2).

Steps of one search, all in the `air` task on core 0, priority 4:

1. Pins as inputs with the S3's pull-down, wait 1 ms, read SCL and SDA. Both high (the board has 2.2 kohm up) or not.
2. **Not high: nothing more is done. The I2C driver is not even created.** This is the case without a board.
3. High: create the bus (once), pull-downs off, write 0x00 to 0x70. No answer: search on.
4. Per channel: CHIP_ID = 0x50, NVM status, settings, read back. **Detected = 0x70 answers and at least one CHIP_ID is right**
   (our choice, 01:42).

| Found | Result |
|---|---|
| Nothing on 0x70 within 5 s | ABSENT. Task ends. As before |
| Switch, but no right CHIP_ID within 5 s | The same: not detected. One line in the UART0 log says that the switch answered |
| Switch, some sensors | Those work. No Pstatic or no Ptotal: no airspeed. No TE: no vario. Retry of the rest once a second |
| All | Normal |
| Disappears after detection | State LOST. Not new = not shown: pair after 100 ms, TE after 200 ms. Search goes on once a second, for ever |
| Reappears | Set up again, values back. The zero is kept |

**What the driver would do on floating pins without pull-ups [S]**, and why the pin test comes first:

- `i2c_new_master_bus()` works without a board. It does not look at the lines. It switches the pins' pull-downs off.
- A transfer on lines that float: either NACK, or no interrupt, and it ends at our 10 ms limit. The wait is on a queue, so
  other tasks run. After a NACK it spins until the bus is free, at most 10 ms more. No endless loop for a finite limit.
- SDA floating low can look like an ACK, and data as zeros. CHIP_ID and `drdy` then refuse it.
- `i2c_master_bus_reset()` does not wait on the S3. NACK and timeout give the same code. NACK is logged at debug level only,
  timeouts as errors. With the pin test, nothing of this happens without a board.
- Bus 0 has its own handle, lock, interrupt and hardware. Shared are only a spinlock for some clock registers (microseconds)
  and a lock taken when a bus is created. The bus is created in the `air` task, so its interrupt is on core 0.
- The board has no carrier: **GPIO6 (AIR_PWR_EN) and GPIO7 are not touched.** The PLAN's state POWER is not built, nor
  its rule about closing a bad channel: without RESET or a 5 V switch, it could not help.

**Channels (INTERFACES.md now): 0 = TE, 1 = Ptotal, 2 = Pstatic.** SET's older texts may say the reverse. One table in
`air_bus.c`, one comment. Read and trigger order stays Pstatic, Ptotal, TE.

After a restart by panic or watchdog (`esp_reset_reason()`), `air_start()` is not called: no circle of restarts.

## 2. Interfaces, fixed

Change only through main session. Piece 1 puts them into the files, with SPDX lines, comments and `extern "C"`.

### components/air_data/include/air_calc.h (plain C)

```c
typedef enum { AIR_STATIC, AIR_TOTAL, AIR_TE, AIR_SENSORS } air_sensor_t; // not the switch channels

typedef struct {
    bool fresh;    // measured since the last cycle, and proved so. false: the rest is not to be used
    float pa;
    float temp_c;  // of the sensor, not of the air
    int64_t t_us;  // middle of the measurement, esp_timer
} air_sample_t;

typedef enum {
    AIR_ZERO_NONE, AIR_ZERO_BUSY, AIR_ZERO_DONE, AIR_ZERO_MOVED, AIR_ZERO_NOISY, AIR_ZERO_LARGE, AIR_ZERO_GAPS
} air_zero_t; // from AIR_ZERO_MOVED: refused. An older good zero stays in use

typedef struct { // everything of one moment. A value whose flag is false is 0
    bool online;                     // the board answers
    bool ok[AIR_SENSORS];
    float pa[AIR_SENSORS], temp_c[AIR_SENSORS];
    int64_t t_us[AIR_SENSORS];       // of the last good sample, 0 = never
    bool q_ok, ias_ok, vario_ok;     // q_ok: only with a zero
    float q_pa, q_sigma_pa;          // Ptotal - Pstatic - zero
    float ias_mps, vario_mps;        // vario: up is positive
    uint8_t zero;                    // air_zero_t of the last attempt
    uint32_t bus_errors, sensor_errors;
    uint16_t cycle_max_us;
} air_out_t;

#define AIR_BURST 11 // bytes from register 0x1D
typedef enum { AIR_READ_NEW, AIR_READ_OLD, AIR_READ_RESTARTED, AIR_READ_BAD } air_read_t;
air_read_t air_decode(const uint8_t b[AIR_BURST], float *pa, float *temp_c); // pa, temp_c only written for NEW

typedef struct { /* private, in the header for its size */ } air_calc_t; // all zero is the start
void air_calc_step(air_calc_t *c, const air_sample_t s[AIR_SENSORS], int64_t now_us, air_out_t *out);
void air_calc_zero(air_calc_t *c, bool start); // false: it moved, stop with AIR_ZERO_MOVED if busy
void air_expire(air_out_t *o, int64_t now_us); // clears what is too old. Also for a task that has stopped sending
```

### components/air_data/include/air_bus.h (plain C: detection, cycle, recovery)

```c
typedef struct { // the hardware, or a simulated board. Transfers: false for any error
    void *ctx;
    bool (*lines_high)(void *ctx);  // pull-downs on, 1 ms, read both, pull-downs off
    bool (*open)(void *ctx);        // creates the bus. Called once, after the lines were high
    bool (*write)(void *ctx, uint8_t addr, const uint8_t *data, size_t len);
    bool (*read)(void *ctx, uint8_t addr, uint8_t reg, uint8_t *data, size_t len);
    void (*reset)(void *ctx);       // nine clocks, then 2 ms
    void (*wait_ms)(void *ctx, uint32_t ms);
    int64_t (*now_us)(void *ctx);
} air_io_t;

typedef enum { AIR_SEARCH, AIR_ABSENT, AIR_LOST, AIR_RUN } air_state_t;
typedef struct { air_state_t state; uint32_t bus_errors, sensor_errors; uint16_t cycle_max_us; /* + private */ } air_bus_t;

void air_bus_init(air_bus_t *b, const air_io_t *io);
uint32_t air_bus_step(air_bus_t *b, air_sample_t s[AIR_SENSORS]); // one try or cycle. Returns ms until the next
```

In RUN the returned wait is the larger of "20 ms since this cycle began" and "12 ms since the last trigger", rounded up.
A late task only makes the gap longer, so no value is read too early. The time is measured, not assumed, so drift does no
harm: that is the comment that explains `vTaskDelay()` instead of `xTaskDelayUntil()`.

### components/air_bmp581/include/air_bmp581.h (ESP-IDF)

```c
typedef struct { int sda, scl; } air_pins_t;
esp_err_t air_start(const air_pins_t *pins); // queue and task. Touches no pin and does not wait
bool air_poll(air_out_t *out);  // newest result. Never waits. False for ever without a board, or if air_start failed
void air_zero(bool start);      // sets an atomic flag for the task
```

### Packet: LINK_VERSION 9

A new type gets a new version: CLAUDE.md asks for it, and so it was when GNSS and NAV came (6 to 7). No old packet changes.

`LINK_AIR = 8`, board to display, 10 Hz (nobody needs 50 yet). **Never sent before a board has been detected.** Little endian, 60 bytes,
Python `struct "<4B10f4H2I"`:

| Offset | Type | Field |
|---|---|---|
| 0 | u8 | `online` |
| 1 | u8 | `ok`: bit 0 Pstatic, 1 Ptotal, 2 TE |
| 2 | u8 | `valid`: bit 0 q, 1 IAS, 2 vario |
| 3 | u8 | `zero`: air_zero_t |
| 4, 8, 12 | f32 x 3 | `pa`: Pstatic, Ptotal, TE |
| 16, 20, 24 | f32 x 3 | `temp_c` |
| 28 | f32 | `q_pa` |
| 32 | f32 | `q_sigma_pa` |
| 36 | f32 | `ias_mps` |
| 40 | f32 | `vario_mps` |
| 44, 46, 48 | u16 x 3 | `age_ms`, 65535 = never or older |
| 50 | u16 | `cycle_max_us` |
| 52 | u32 | `bus_errors` |
| 56 | u32 | `sensor_errors` |

`LINK_AIR_ZERO = 17`, PC to board, no payload. Refused unless `lying_still()`.
All floats finite, else the board sends 0 and clears the flag. A decoder refuses a wrong length and floats that are not finite.

| | Result |
|---|---|
| Old display, new firmware | "Board sends version 9, not 8", no horizon. As at every earlier version |
| New display, old firmware | "Board sends version 8, not 9" |
| New both, no board | Bytes as before except the version and the CRC. Screens as before |

**So firmware, PC and the phone's app must be installed together, also without a board** (question 1).

## 3. What the portable part does

- Decode: `drdy` = 1, `por` = 0, bits 5 to 7 = 0, else not new. 24 bits; temperature signed. Range 30 to 125 kPa.
- Refuse: 10 equal raw values in a row; Pstatic faster than 1200 Pa/s (judged against the last good one, at most 100 ms old).
- Pair: both fresh and their times within 1.5 ms. IAS = sqrt(2 q / 1.225), shown from 3 sigma.
  Sigma = sqrt(2) x sqrt(6^2 + (0.5 x degrees since the zero)^2) Pa.
- Zero: mean of 10 s. Refused: moved, over 10 % missing, noise over 1 Pa, mean over 150 Pa. RAM only.
- Vario: TE only, density from the TE pressure in the standard atmosphere, two filters of 0.5 s, real time steps. Not valid for
  2 s after start or gap. No airspeed limit, no aircraft type.
- Not built now: checks against GPS height or TE, hose warnings, true airspeed.

## 4. Tasks

### Files and owners

| Owner | Files |
|---|---|
| firmware-developer | `components/air_data/**`, `components/air_bmp581/**`, `components/link/include/link.h`, `components/ahrs_task/**`, `main/**` |
| display-developer | `display/**` with its tests, `android/**` with `android/test/**` |
| test-engineer | `test/**`: new `test/cases/test_air.c`, `test/cases/air_fake.c/.h`, `test/host/no_board.py`, `test/target/no_board.py`; additions to `test_cases.h/.c`, `test/host/main.c`, `run.py`, the CMake files of `test/target` |
| Main session | COM12, this file |

**Nobody changes** `components/nav_core/`, `sim/`, `imu_lsm6dsox`, `mag_lis3mdl`, `gnss_ubx`, `ble_link`, `calib`, `sdkconfig*`.

### Pieces, in the order of review

Each piece is given to a new reviewer alone. **No new piece is started while one is unreviewed.** The owners firmware, display and test are
now the same agent, `developer`, with one piece at a time ([TEAM_PROMPT.md](../TEAM_PROMPT.md)).

| # | Piece | Owner | Needs | Ready | Passes when |
|---|---|---|---|---|---|
| 0 | Baseline of commit 3c5ae72: `sim/run.py` and `regress.py` results, host frames, screen pictures, saved outside the project. **First of all `test/target/no_board.py`**, so that main session can measure today's firmware, 3 runs | test, display | - | 02:05 | Files exist, spread known |
| 1 | **Headers and packet**, section 2. link.h, empty functions, CMake | firmware | - | 02:15 | `idf.py build` clean |
| 2 | Decoders: `ahrs_link.py` and `Link.kt`, version 9, with tests | display | 1 | 02:35 | Fixed 60 bytes decode to the same in both; damage refused |
| 3 | `air_calc.c` | firmware | 1 | 02:35 | Tests of piece 5 |
| 4 | `air_bus.c` | firmware | 1 | 02:50 | Tests of piece 5 |
| 5 | Simulated board and `test_air.c`; may be reviewed in two halves, calc then bus | test | 1 | 03:05 | `test/host/run.py` |
| 6 | `air_bmp581.c`, `main.c` | firmware | 4 | 03:25 | Clean build, `tools/lint.py` |
| 7 | `ahrs_task.c`, `telemetry.c`: poll, send, zero command | firmware | 1, 6 | 03:40 | Build, lint, no-board proof on the PC |
| 8 | PC screens: IAS, VARIO, state, `AIR DATA LOST` | display | 2 | 03:20 | `test_display.py`, pictures |
| 9 | Phone: the same two fields | display | 2, 8 | 03:50 | `android/test/run.py`, `gradlew assembleDebug lintDebug` |
| 10 | ZERO button on the PC, answer in plain words | display | 7, 8 | 03:50 | `test_display.py` |
| 11 | **No-board proof**, host and board scripts | test | 1 | 03:30 | Section 5 |
| 12 | Whole: all tests, then board runs | test, main session | all | 04:20 | Section 5 |

The times in the table no longer apply.

### Details that are easy to get wrong

- `main.c`: `air_start()` **before** `ahrs_task_start()`, so that the queue exists before the sensor loop reads it. It only creates the
  queue and the task. An error is logged and the start goes on. (PLAN said last.)
- `air_bmp581.c`: stack 4096 static, priority 4, core 0, pinned. Queue length 1, `xQueueOverwrite()`. Publishes only after the
  first detection. ABSENT: log one line, `vTaskDelete(NULL)`. Not in the task watchdog. Log on a change of state only.
- `lines_high()` in RUN is never called. After `open()` it uses only `gpio_set_pull_mode()` and `gpio_get_level()`: `gpio_set_direction()`
  would disconnect the I2C controller.
- LOST, once a second: lines not high: `reset()`, look again; still not high: wait for the next second. High: write 0x00 to
  0x70 and set the sensors up. After any error in RUN: close all channels. The switch answers: that sensor is at fault. It
  does not: LOST, end the cycle.
- Trigger time = middle of before and after the transfer, + 5.2 ms. Transfer over 2 ms: that sample is not fresh.
- `ahrs_task.c`: `air_poll()` after `poll_gnss()`; until its first true, return at once. Then 10 times a second `air_expire()` and
  the packet, also when the air task is silent. During zeroing `air_zero(false)` as soon as `lying_still()` is false.
  **No call into the engine.**
- Displays: until the first `LINK_AIR` in this session nothing is drawn, no alarm, no empty box. After it: values, or `---` when the flag is
  off or no packet came for 0.5 s. `TAS EST` stays as it is. Alarm `AIR DATA LOST` only if `online` was 1 and is gone.
- Units on the PC and the phone: **km/h, m, m/s** (the customer, 2026-12-25; replaces knots and feet).

## 5. Proof

### No board, never cut

| # | What | Pass |
|---|---|---|
| N1 | Host: simulated empty pins, 10 s | `open`, `write`, `read`, `reset` called **0 times**; ABSENT after 5 s; no sample |
| N2 | Host: lines high but nobody answers; floating garbage; ACK with zeros | ABSENT after 5 s, bounded time for each step. Also: 0x70 answers but no CHIP_ID is right |
| N3 | `git diff 3c5ae72 -- components/nav_core sim components/imu_lsm6dsox components/mag_lis3mdl components/gnss_ubx components/ble_link components/calib sdkconfig.defaults` | Empty |
| N4 | `sim/run.py` and `sim/attack/regress.py` against the baseline. Never `--final` | Results equal, value for value |
| N5 | Host frames of the seven old packets against the baseline | Equal except version byte and CRC |
| N6 | PC screens with the same state and no `LINK_AIR` | Pictures equal, pixel for pixel, all styles. Same alarms |
| N7 | `android/test/run.py` without `LINK_AIR` | The same views and alarms as before |
| N8 | COM12, old firmware 3 runs of 1 minute, new firmware the same, the board still, nothing on GPIO4/5 | See below |

N8 compares, from `test/target/no_board.py COM12 --out FILE` and `--compare OLD NEW`: packets per second of each type (within 2 %), no type 8,
time of the first attitude after reset (within 0.3 s), `restarts`, `gaps`, `i2c_errors`, `overruns` not higher, `busy_permille` within 5, `filter_max_us` within
10 %, attitude within 0.5 degrees. If the 3 old runs differ more than a limit, their spread is the limit. The script must read version 8 and 9.

### Simulated board, host

Normal; one sensor missing; two missing; all gone after detection; cable gone and back; dead bus; SDA held until nine clocks; `por` in RUN; `drdy` = 0; all 0x00 and all
0xFF; late task; trigger over 2 ms; reset value 0x7F7F7F; equal values; jump. Always: **no sample marked fresh that is not**, invalid within 100/200 ms,
other sensors go on, steps bounded, back within 2 s, zero kept. Calculation: IAS and vario against known values, zero with each refusal.

### COM12, only the main session, in this order

1. `test/target/no_board.py` on the present firmware, after a check that it is 3c5ae72 (else build and flash that).
2. `python test\target\run.py COM12`, then flash the main project **again**.
3. `test/target/no_board.py` on the new firmware, compare. `display/status.py COM12`.
4. UART0 log, if its port is there: one air line, no loop. Not possible: say so.

Before flashing: read out nothing, erase nothing. The NVS calibration is kept by a normal flash.
**No real air data board exists. Everything about real sensors stays unproved**, and the report must say so.

## 6. If time runs short, cut in this order

1. Piece 10 with the zero, and so IAS on the screens (pressures and vario stay).
2. Piece 9: phone fields. **Its decoder with version 9 (piece 2) stays**, else the phone shows nothing.
3. Vario and IAS in the less used PC styles.
4. Retry of a single failed sensor in RUN; it then comes back only after a loss of the whole board.

Never cut: rule 0 and N1 to N8, old values never shown as new, lint, build without warnings, a reviewer's yes. If piece 7 is not
accepted at 04:20, commit only what is accepted and does not run on the board, and leave the present firmware on it.

## 7. Not done now

Air data in the attitude filter: needs the customer's separate yes. No change of the engine. No new flash writes. No 5 V switch or
RESET. No 50 Hz recording. No storing of the zero. No unit setting: metric only.

## 8. Questions for the customer

State of each one: [STATUS.md](STATUS.md), rows 28 to 30.

| # | Question | Advice, used until answered |
|---|---|---|
| 1 | The packet version goes from 8 to 9, so **the phone's app must be updated together with the board**, else the phone shows no horizon. Will you install the new app? | Yes. Until then keep the old firmware on the board, if the phone is needed |
| 2 | Search for the board only during the first 5 s after power-on? | Yes: simplest, and surely "as before". A cable that was loose at start then needs a restart, and nothing warns about it |
| 3 | Zero only with a button on the PC? The phone cannot send | Yes |

Can wait: vario filter time, the filter's use of airspeed.

## 9. Corrections from code-reviewer, all accepted

**BREAKDOWN REVIEWED: sound, go on. MUST-FIX: 1 to 6 before piece 1 is fixed, 7 to 12 in later pieces.** By reading only, nothing run.
Checked OK: 60 bytes and all offsets; sensor registers and status bits against DS004-13; driver claims against i2c_master.c v6.1.1.
HEADERS
1. air_out_t has no time of the PAIR. Pstatic and Ptotal both good but triggered over 1.5 ms apart: their t_us stay new, so air_expire() keeps the old q and IAS. Add `int64_t q_us`, expire q and IAS on it.
2. No time of publishing. If the air task hangs, `online` stays 1 and `AIR DATA LOST` never comes. Add `int64_t out_us`; air_expire() clears `online` when it is older than one LOST period plus its longest step. State the number.
3. Who fills online, bus_errors, sensor_errors, cycle_max_us? air_calc_step() has no input for them. Say it: calc sets 0, the task fills them afterwards. cycle_max_us saturates at 65535.
4. air_zero(bool) as one flag: start, then stop before the task has read it (LOST steps once a second): the start is lost without an answer. Use none/start/stop; a stop on an unread start gives AIR_ZERO_MOVED.
5. LINK_AIR_ZERO refused by lying_still(): no answer, and `zero` still shows an old DONE. The user believes it was zeroed. A refusal must show AIR_ZERO_MOVED.
6. open() that fails halfway, and ABSENT after open(): release devices and bus before vTaskDelete, never open() again. air_io_t needs a close().
LATER PIECES
7. After a TIMEOUT the driver's next transfer starts nine clocks and the transfer at once, without waiting. So 'does the switch answer?' right after one bad sensor may fail, and one sensor looks like a dead bus. After a failed transfer: reset() with its 2 ms first, then ask the switch.
8. vTaskDelay(n) lasts n-1 to n ms. Use n+1, and let air_bus.c check now - trigger >= 12 ms just before each read; else not fresh.
9. Trigger failed or over 2 ms, but the sensor got it: the next read has drdy = 1 with an unknown time. Must not be fresh. Clear the stored trigger time before each trigger, and test this.
10. Sensor set-up: clear `por` first, then write, then read back. Otherwise a restart in between is hidden.
11. Zero uses the RAW Ptotal - Pstatic, not after the old zero. air_calc_step() runs also while LOST, so a zero in progress ends with GAPS. No NaN into filters or sums.
12. Displays: after a crash the firmware starts without air data and LINK_AIR just stops. The same session must then show `---` AND `AIR DATA LOST`.

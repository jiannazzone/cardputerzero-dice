# Spike findings — CardputerZero (full, Kickstarter C154), 2026-12-10

## Platform
- Debian 13 trixie, kernel 6.18.39+rpt-rpi-v8. Docker `debian:trixie` arm64 builds run as-is (static binary, 2.6 MB).
- The default user created by M5 Imager is in `input`, `i2c`, `gpio`, `spi`: keyboard + IIO readable **without sudo**.
- Display framebuffer is `/dev/fb0` named `panel-mipi-dbid` (M5's skill notes say `fb_st7789v` on fb1 — wrong for this image). Detect by scanning `/proc/fb` for either name.

## Model detection
- IIO names: `iio:device0=m5ioe1`, `iio:device1=bmi270`, `iio:device2=bmm150`. Index is NOT stable — look up by `name`.
- Device tree has `bosch,bmi270` / `bosch,bmm150` / `sony,imx219` with `status=okay`. Use IIO name lookup as the primary check (works whether or not the Lite's DT keeps a disabled node).

## IMU (BMI270)
- sysfs `in_accel_*_raw` × `in_accel_scale` (0.002394 m/s² per LSB → ±8 g range). Gyro scale 0.001065 rad/s per LSB.
- Accel ODR 100 Hz (0.78–1600 available), gyro 200 Hz. Triggered buffer exists (`buffer0/`, `scan_elements/`) if ever needed.
- Read cost ≈ 0.5 ms per axis: 3-axis accel ≈ 640 Hz, accel+gyro ≈ 312 Hz. Persistent fd + `pread` ≈ 10% faster than open/read/close. Polling at 50–100 Hz on a worker thread is cheap.
- Shake profile (|a| deviation from 1 g):
  - At rest: 0.01 g, gyro ~1 dps.
  - Tilting / reorienting: dev mostly < 0.3 g (occasionally 0.5), gyro 200–550 dps.
  - Vigorous shaking: dev oscillates 0 → 3.7 g every sample, gyro up to ~1200 dps.
  - => Use accel deviation, not gyro. Single-sample threshold (0.6 g ×3) works but is twitchy; production detector should use a short window (e.g. ~150 ms mean dev > 0.35 g to start, < 0.1 g for 300 ms to settle).

## Keyboard (`/dev/input/event3`, "tca8418c", by-path `platform-3f804000.i2c-event`)
- Digits 3–9 → `KEY_3`..`KEY_9` (codes 4–10). a/d/Backspace/Enter/Space are standard codes.
- **Shift** = `KEY_LEFTSHIFT`, a normal held modifier; Shift+3 still sends `KEY_3`. One-shot tap: driver delays the Shift *up* until after the next key, so "is Shift down" tracking is enough.
- **Sym** = code 383 (`KEY_CD`), **Fn** = code 389 (`KEY_DVD`). Driver does layer translation itself: Fn+F → `KEY_UP`; Sym+`-`/`+`/`=` → codes 71/72/73, which Linux calls `KEY_KP7/8/9` (M5 keymap file maps them back to symbols). LVGL's evdev must not be trusted for these — map raw codes ourselves.
- **No autorepeat** (no value=2 events even on 1.1 s holds) → long-press Esc must be timer-based.
- Timing: key-down timestamps are fine-grained (µs). Key-up timestamps are quantized to ~23.4 ms after the down (driver polls for release), so credit entropy to key-downs only.

## Battery (bq27220, `/sys/class/power_supply/bq27220-0`)
- `voltage_now` µV (4161000), `current_now` µA (0 when on USB / idle), `temp` 0.1 °C, `charge_now`, `capacity`, `cycle_count`. Slow-moving — a flavour input, not a primary entropy source.

## RTC
- rx8130 via `rtc-ds1307` driver; `/sys/class/rtc/rtc0/{date,time,since_epoch}` world-readable, `/dev/rtc0` root-only. 1 s resolution.

## Dice roller (end-to-end on device)
- Add/remove (Shift+digit), ADV/DIS, Sym+`-` modifier, Enter roll, shake-to-roll, Backspace clear, Esc quit: all worked.
- Typical seed inputs per roll: 5–10 key edges, battery/rtc/thermal/clock samples, and 32–94 IMU samples when the device moved.
- Self-tests (BLAKE2s, ChaCha20 RFC 8439 vectors, chi-square for d4–d100) pass.

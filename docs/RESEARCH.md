# CardputerZero D&D Dice Roller — Research Notes (2026-12-10)

## 1. What the linked repo actually is

`m5stack/CardputerZeroRepository` is **only the apt package repository** (signed Debian index on
GitHub Pages, `.deb`s as Release assets). It holds one sentinel package. It is where a finished app
gets *published*, not an SDK. The SDK and the official app sources live in the
[`CardputerZero` GitHub org](https://github.com/CardputerZero).

## 2. Platform summary

| | |
|---|---|
| Compute | Raspberry Pi **CM0** (RP3A0/BCM2837, 4× Cortex-A53 @ 1 GHz, aarch64), 512 MB RAM, microSD |
| OS | Raspberry Pi OS / Debian **13 trixie**, arm64 (M5 fork of `pi-gen`) |
| Display | 1.9" **ST7789V3, 320 × 170**, Linux fbdev (`fb_st7789v`, often `/dev/fb1` — scan `/proc/fb`, don't hard-code `/dev/fb0`) |
| Keyboard | 46-key matrix on **TCA8418** (I2C 0x34), kernel driver `tca8418_keypad_m5stack` → evdev `/dev/input/by-path/platform-3f804000.i2c-event`. Modifiers: shift / fn / sym (hold, one-shot, double-tap lock). **No dedicated arrow keys** — arrows are fn+F/X/Z/C (Up/Down/Left/Right). |
| Battery | 3.7 V lithium (docs say 1750 mAh; press says 1500), fuel gauge **BQ27220** via `bq27xxx_battery` → `/sys/class/power_supply/<type=Battery>/` |
| RTC | **RX8130CE** (I2C 0x32) → `/dev/rtc0` |
| Audio | ES8389 codec, 1 W speaker, MEMS mic, 3.5 mm TRRS |
| Other | IR TX/RX, Wi-Fi 4, BT 4.2, Grove, 14-pin EXT header, USB-A + 2× USB-C |
| App UI stack | **C++ / LVGL 9.5**, CMake; desktop SDL simulator; device uses fbdev + evdev |
| Launcher | APPLaunch — scans `/usr/share/APPLaunch/applications/*.desktop` |

## 3. Model variants (the part that matters for us)

| Row | CardputerZero (C154/C154-B, Kickstarter) | **Lite** (C155/C155-B) | CardputerZero v1.0 (C154-V1, retail) |
|---|---|---|---|
| BMI270 6-axis IMU | Yes | **No** | Yes |
| BMM150 magnetometer | Yes | No | **No** |
| IMX219 8 MP camera | Yes | No | Yes |
| 32 GB microSD included | Yes | No | Yes |
| Battery gauge, RTC, keyboard, display, audio, IR | Yes | Yes | Yes |

So there are really **three** hardware configurations, and the only one that matters to the dice app
is "IMU present or not". Battery voltage and RTC are available on every model.

**Detection — do it at runtime, ship one `.deb`.** M5's own apps do it this way:
- `Compass` / `FactoryTest`: scan `/sys/bus/iio/devices/*/name` for `bmi270` (and `bmm150`).
- `FactoryTest` model ID: searches `/proc/device-tree` for an enabled node with
  `compatible = "bosch,bmi270"` (and `"sony,imx219"`); both present → full, else Lite.
- Do **not** hard-code `iio:device0` — the index isn't guaranteed.

## 4. Hardware interfaces for the entropy sources

All are plain sysfs/dev reads; no root or custom drivers needed.

| Source | Where | Models | Notes |
|---|---|---|---|
| Accelerometer | `<iio>/in_accel_{x,y,z}_raw` × `in_accel_scale` | IMU only | Each read = an I2C transaction; poll on a worker thread at ~50–100 Hz. Low bits are sensor noise → good entropy. |
| Gyroscope | `<iio>/in_anglvel_{x,y,z}_raw` × `in_anglvel_scale` | IMU only | Great during a shake. |
| Magnetometer | `<iio bmm150>/in_magn_*_raw` | KS full only | Optional bonus. |
| Battery | `voltage_now` (µV), `current_now` (µA), `temp`, `charge_now`, `power_avg` | All | Changes slowly; low entropy on its own. `current_now` jitters more than voltage. |
| RTC | `/dev/rtc0` (`RTC_RD_TIME` ioctl) | All | 1-second resolution — mostly a "flavour" input. |
| High-res clock | `clock_gettime(CLOCK_MONOTONIC_RAW)` ns | All | The low bits at the moment of a keypress are the real workhorse. |
| Keypress timing | evdev `input_event.time` (µs) for every key down/up | All | **Primary source on the Lite.** Human timing jitter at µs resolution is genuinely unpredictable. |
| CPU temp | `/sys/class/thermal/thermal_zone0/temp` | All | Small extra input. |

The kernel BMI270 IIO driver (mainline since ~6.13) supports raw reads + scale, a triggered buffer,
and `sampling_frequency` via `read_avail`; M5's apps just poll the `_raw` files, which is enough for
shake detection.

## 5. Toolchain & workflow

- Start from [`CardputerZero/Template`](https://github.com/CardputerZero/Template) (MIT): MVVM-ish
  LVGL app, `linux_input` with long-press support, `device_status` (battery %), packaging via CPack.
- **Mac dev loop:** `cmake --preset darwin-arm64 && cmake --build --preset darwin-arm64-dbg` gives a
  320×170 SDL simulator with a virtual keypad. Needs CMake ≥ 3.31, Ninja, SDL2, fmt, libpng,
  libjpeg-turbo, FreeType (Homebrew).
- **Device build:** `cp0-cross` preset needs an `aarch64-linux-gnu` GCC + an auto-downloaded BSP
  sysroot — practical on Linux or in a Docker container on the Mac. Alternative: `cp0-native` preset
  built directly on the CardputerZero over SSH (slow but simple).
- Package: `cmake --workflow --preset cp0-cross-package` → `dist/<App>_<ver>_arm64.deb`;
  `deploy.sh` pushes over SSH. App registers via `.desktop` in `/usr/share/APPLaunch/applications`.
- Store: `app-builder.json` declares permissions (we'd set `"imu": true`), needs 4 clean 320×170
  screenshots; publish via `czdev publish` or https://dev.cardputer.cc/#/upload, which ends up in
  `CardputerZeroRepository`.
- Launcher conventions: short **Esc** = back one level, **long Esc** = quit app; launcher can SIGINT
  on long Home hold.

## 6. Proposed app design (draft for discussion)

**Randomness pipeline (no `rand()`, no `/dev/urandom`)**
1. Entropy pool: feed every sample (keypress µs timestamps, battery µV/µA, RTC, ns clock, IMU
   raw axes during shake) into a running hash (BLAKE2s or SHA-256, ~200 lines, no deps).
2. On each roll, finalize the hash → seed a small CSPRNG-ish generator (ChaCha20 core or
   xoshiro256\*\*).
3. Map to dice faces with **rejection sampling** (no modulo bias) so every face is exactly fair.
4. Optional "entropy" screen showing which sources fed this roll — fun and transparent.

Battery + time alone are guessable; mixing in keypress timing (all models) and IMU noise (full
models) is what makes the rolls genuinely unpredictable. Fairness comes from step 3 either way.

**Variant behaviour**
- IMU present: shake to roll. Detect |a| deviating from 1 g past a threshold; while shaking, dice
  tumble on screen and IMU samples pour into the pool; roll resolves ~150 ms after motion stops.
  Enter/Space also rolls.
- No IMU: Enter/Space rolls; same tumble animation (driven by the PRNG, not physics); hint line
  says "Press ⏎ to roll" instead of "Shake or ⏎".

**Controls (no arrow keys needed)**
- `1`–`7` add d4 / d6 / d8 / d10 / d12 / d20 / d100; `Shift`+digit removes one; `Backspace` clears.
- `A` advantage / `D` disadvantage (applies to d20s; toggles, mutually exclusive).
- `+` / `-` adjust flat modifier. `Enter`/`Space` roll. Short `Esc` back, long `Esc` quit.

**Screen (320 × 170)**
- Top strip: dice pool chips, e.g. `1d8  3d6  +2  ADV`.
- Middle: animated dice area (polygon shapes per die type).
- Bottom: plain-text readout, e.g. `d8:5  d6:2,6,3  +2 = 18` — glanceable, large total.

## 7. Open questions

1. Which model(s) do you physically have? (Affects what we can test on-device.)
2. Cross-compile via Docker on your Mac, or build on the device over SSH?
3. Want a roll history / saved presets (e.g. "Longsword 1d8+3")?
4. Publish to the CardputerZero App Store eventually, or personal use?

## Sources

- https://github.com/m5stack/CardputerZeroRepository
- https://docs.m5stack.com/en/CardputerZero
- https://github.com/CardputerZero/Template (incl. `.agents/skills/cardputerzero-peripherals`)
- https://github.com/CardputerZero/Compass, https://github.com/CardputerZero/FactoryTest,
  https://github.com/CardputerZero/launcher, https://github.com/CardputerZero/skill,
  https://github.com/CardputerZero/pi-gen
- https://www.cnx-software.com/2026/05/25/cardputerzero-a-raspberry-pi-cm0-pocket-computer-for-makers/
- https://www.hackster.io/news/m5stack-unveils-the-cardputerzero-an-all-in-one-pocket-sized-gadget-powered-by-the-raspberry-pi-cm0-1cdfe005d71d
- https://openelab.io/blogs/learn/m5stack-cardputer-zero-pocket-linux-computer-guide
- https://patchew.org/linux/20241027172029.160134-1-justin@justinweiss.com (BMI270 IIO driver buffer/ODR)

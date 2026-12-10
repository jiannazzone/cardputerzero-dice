# Dice — the CardputerZero app

C++17 / LVGL 9.5 app for the M5Stack CardputerZero (320×170 LCD, 46-key keyboard), with a desktop
simulator for macOS/Linux. Started from [CardputerZero/Template](https://github.com/CardputerZero/Template)
(MIT, see `LICENSE` and `TEMPLATE_UPSTREAM_COMMIT`); its display/simulator shell and CMake setup
remain, the rest is this app's own.

## Build and run

**Simulator (macOS)** — Homebrew: `cmake ninja sdl2 fmt libpng jpeg-turbo freetype pkgconf`

```sh
cmake --preset darwin-arm64
cmake --build --preset darwin-arm64-dbg
./build/darwin-arm64/Debug/cardputer_dice
```

Type on the Mac keyboard or click the keys drawn on the device shell. Hold `` ` `` to simulate
shaking; F1/F2 are the debug "force nat 1 / 20" keys (Fn+1 / Fn+2 on the device).

Scripted runs (UI tests, store screenshots): `DICE_SCRIPT="8 a ret w:1000 shot quit"` — key names
tap keys, `h:<key>`/`r:<key>` hold/release, `w:<ms>` waits, `shot` saves a 320×170 PNG to
`$HOME/Pictures/Screenshots`. See `Script` in `src/app/app.cpp`.

**Device package** (Docker, Debian trixie arm64; native on Apple Silicon)

```sh
./build-device.sh                               # -> dist/Dice_<version>_rev1_arm64.deb
CP0_USER=<device-login> ./install-device.sh     # apt-installs over SSH; open "Dice" in the launcher
```

The package installs `/usr/bin/cardputer_dice`, the launcher entry and icon under
`/usr/share/APPLaunch`, and licenses under `/usr/share/doc/cardputer_dice`.

## Layout

| Path | What |
|---|---|
| `src/model/` | Dice pool, rolls, history; BLAKE2s/ChaCha20 (`crypto.hpp`); presets and settings files |
| `src/platform/` | Raw evdev keys, entropy (keys, battery, RTC, IMU + shake detection), audio, volume |
| `src/viewmodel/` | `DiceController`: key handling and app state (no LVGL) |
| `src/view/screens/` | `DiceScreen`: tray, total panel, key legend, pages, animation and sound cues |
| `src/app/` | App shell, simulator window and clickable shell keyboard |
| `src/config/` | LVGL configs (`lv_conf_cm0.h` device, `lv_conf_desktop.h` simulator) |
| `third_party/miniaudio/` | Audio output (public domain / MIT-0) |
| `.agents/skills/` | M5Stack's agent notes for CardputerZero apps (reference) |

Controls and design decisions: [`../docs/DESIGN.md`](../docs/DESIGN.md).

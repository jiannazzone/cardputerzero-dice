# CardputerZero Dice

A D&D dice roller for the [M5Stack CardputerZero](https://docs.m5stack.com/en/CardputerZero)
(Raspberry Pi CM0, 320×170 screen, 46-key keyboard).

- Pick dice with the keys right under the screen (`3`–`9` = d4 d6 d8 d10 d12 d20 d%).
- Advantage / disadvantage for d20s, glanceable text total next to animated dice.
- **No built-in RNG.** Rolls are seeded from on-device data — keypress timing, battery
  gauge, RTC, temperature, and (on models with the BMI270 IMU) accelerometer/gyro noise —
  hashed with BLAKE2s into a ChaCha20 stream, with rejection sampling so every face is fair.
- Shake to roll on models with an IMU; works the same (minus shaking) on the CardputerZero Lite.

## Status

Working v0 with flat dice, tested on a full CardputerZero. Not yet tested on a Lite; presets,
sound, and the 3D dice look are still to come.

![Simulator screenshots](docs/screenshots/simulator-v0.png)

**Controls:** tap `3`–`9` to add a die · hold a die key + `F`/`X` to add/remove · `Shift`+digit
removes one · `A`/`D` advantage/disadvantage · `Enter`/`Space` or shake to roll · `Backspace`
clear · `Tab` history · `E` entropy view · hold `Esc` to quit · `P` FPS overlay (device).

| Path | What |
|---|---|
| [`docs/RESEARCH.md`](docs/RESEARCH.md) | Hardware, model differences (full / Lite / retail), OS, SDK |
| [`docs/DESIGN.md`](docs/DESIGN.md) | UX decisions: layout, controls, animation, v1 extras |
| [`spike/`](spike/) | Headless hardware spike: model detection, IMU bench, key logger, entropy + dice CLI |
| [`spike/FINDINGS.md`](spike/FINDINGS.md) | What the spike measured on a real device |
| [`app/`](app/) | The LVGL app (C++, LVGL 9.5), built on [CardputerZero/Template](https://github.com/CardputerZero/Template) (MIT) |
| [`docs/prototypes/dice-3d.html`](docs/prototypes/dice-3d.html) | Parked 3D dice prototype for the next iteration |

## Building

**Spike** (Docker on an Apple Silicon Mac builds a static arm64 binary natively):

```sh
cd spike
./build.sh
CP0_USER=<device-login> ./run.sh info     # or: imubench, shake, keys, dice, selftest
```

**App simulator** (macOS, Homebrew: cmake ninja sdl2 fmt libpng jpeg-turbo freetype pkgconf):

```sh
cd app
cmake --preset darwin-arm64 -DCMAKE_FIND_FRAMEWORK=LAST   # avoids stale png.h from Mono.framework
cmake --build --preset darwin-arm64-dbg
./build/darwin-arm64/Debug/cardputer_dice    # hold ` to simulate shaking
```

**Device package** (Docker builds natively for arm64 on Apple Silicon; installs via apt over SSH):

```sh
cd app
./build-device.sh                               # -> dist/Dice_<version>_rev1_arm64.deb
CP0_USER=<device-login> ./install-device.sh     # then open "Dice" from the launcher
```

## License

MIT — see [LICENSE](LICENSE). Code under `app/` derived from
[CardputerZero/Template](https://github.com/CardputerZero/Template) also carries M5Stack's MIT
notice in [`app/LICENSE`](app/LICENSE).

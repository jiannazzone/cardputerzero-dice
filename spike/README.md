# dicespike

Headless hardware spike for the CardputerZero dice roller. No graphics: it prints to your SSH
terminal and reads the device's own keyboard directly.

```sh
./build.sh                          # Docker (debian:trixie arm64) -> build/dicespike, static
CP0_USER=<login> ./run.sh info      # model detection, sensors, input devices, keymap
CP0_USER=<login> ./run.sh imubench  # BMI270 read rate (open/read/close vs pread)
CP0_USER=<login> ./run.sh shake 20  # stream |a| / gyro to tune the shake threshold
CP0_USER=<login> ./run.sh keys 60   # raw key codes + µs timestamps (type on the device)
CP0_USER=<login> ./run.sh dice      # interactive roller on the device keyboard
CP0_USER=<login> ./run.sh selftest  # BLAKE2s/ChaCha20 vectors + chi-square fairness
```

Add `CP0_SUDO=1` if keyboard/IIO aren't readable as your user. `CP0_HOST` defaults to
`cardputer.local`. `keys` and `dice` grab the keyboard exclusively (so the launcher doesn't also
react); pass `--no-grab` to disable.

Dice keys: `3..9` = d4 d6 d8 d10 d12 d20 d100, shift+digit removes, Backspace clears,
`A`/`D` advantage/disadvantage, `-`/`=` modifier, Enter/Space roll, Esc quits. Shake rolls on
models with an IMU.

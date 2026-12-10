#!/bin/sh
# Build the CardputerZero .deb in Docker (Debian trixie arm64) -> dist/Dice_<ver>_rev1_arm64.deb
set -eu
cd "$(dirname "$0")"
docker build -q -t cardputer-dice-build docker >/dev/null
# Mount the whole repo (the package includes the top-level LICENSE); build in app/.
docker run --rm --platform linux/arm64 -v "$PWD/..":/src -w /src/app cardputer-dice-build sh -c '
    set -e
    cmake --preset cp0-native -DCM0_SDK_ROOT=/ >/dev/null  # the container itself is the trixie sysroot
    cmake --build --preset cp0-native-rel
    cd build/cp0-native && cpack -C Release
'
ls -1 dist/*.deb

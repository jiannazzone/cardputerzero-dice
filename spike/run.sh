#!/bin/sh
# Copy dicespike to the device and run it there.
#   CP0_USER=pi ./run.sh info
#   CP0_USER=pi CP0_SUDO=1 ./run.sh dice
# Env: CP0_HOST (default cardputer.local), CP0_USER (required), CP0_SUDO=1 to run as root.
set -eu
cd "$(dirname "$0")"
HOST="${CP0_HOST:-cardputer.local}"
: "${CP0_USER:?set CP0_USER to your device login, e.g. CP0_USER=pi}"
TARGET="$CP0_USER@$HOST"
[ -x build/dicespike ] || ./build.sh
scp -q build/dicespike "$TARGET:/tmp/dicespike"
SUDO=""; [ "${CP0_SUDO:-0}" = "1" ] && SUDO="sudo"
exec ssh -t "$TARGET" "$SUDO /tmp/dicespike $*"

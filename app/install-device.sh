#!/bin/sh
# Copy the newest .deb to the device and install it. CP0_USER required, CP0_HOST defaults to cardputer.local.
set -eu
cd "$(dirname "$0")"
HOST="${CP0_HOST:-cardputer.local}"
: "${CP0_USER:?set CP0_USER to your device login}"
DEB=$(ls -t dist/*.deb | head -1)
scp -q "$DEB" "$CP0_USER@$HOST:/tmp/"
ssh "$CP0_USER@$HOST" "sudo apt-get install -y --no-install-recommends /tmp/$(basename "$DEB")"

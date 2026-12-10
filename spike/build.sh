#!/bin/sh
# Build dicespike for the CardputerZero (linux/arm64) inside Docker.
set -eu
cd "$(dirname "$0")"
docker build -q -t dicespike-build docker >/dev/null
mkdir -p build
docker run --rm --platform linux/arm64 -v "$PWD":/src dicespike-build \
    g++ -std=gnu++17 -O2 -Wall -Wextra -static -pthread -o build/dicespike src/main.cpp
file build/dicespike 2>/dev/null || true

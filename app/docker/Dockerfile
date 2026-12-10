# Native arm64 build environment matching the CardputerZero image (Debian 13 trixie).
# On an Apple Silicon Mac this runs without emulation.
FROM --platform=linux/arm64 debian:trixie
RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential cmake ninja-build git ca-certificates pkg-config file \
        libfreetype-dev libpng-dev libjpeg-dev libfmt-dev zlib1g-dev \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /src

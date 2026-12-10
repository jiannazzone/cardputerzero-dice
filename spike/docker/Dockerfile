# Debian trixie arm64 = same distro/glibc as the CardputerZero image. On an Apple Silicon Mac this
# runs natively (no emulation, no cross-compiler needed).
FROM --platform=linux/arm64 debian:trixie
RUN apt-get update && apt-get install -y --no-install-recommends g++ make ca-certificates \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /src

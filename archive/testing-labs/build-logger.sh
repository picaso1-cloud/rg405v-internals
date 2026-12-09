#!/bin/sh
# Cross-build the RG405V Stick Logger clone.
# Requires an aarch64 cross gcc, SDL2 headers, and an aarch64 SDL2/SDL2_ttf
# library sysroot (runtime libs copied from the device):
#   /tmp/rg405v-sysroot/usr/lib/libSDL2.so
#   /tmp/rg405v-sysroot/usr/lib/libSDL2_ttf.so
set -e
CROSS="${CROSS:-aarch64-linux-gnu-}"
SYSROOT="${SYSROOT:-/tmp/rg405v-sysroot}"
"${CROSS}gcc" -O2 -Wall -Wextra -D_GNU_SOURCE -I/usr/include/SDL2 \
    padtest_logger.c \
    -L"${SYSROOT}/usr/lib" -lSDL2 -lSDL2_ttf \
    -Wl,--allow-shlib-undefined -lm \
    -o rg405v-padlog

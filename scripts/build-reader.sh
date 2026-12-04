#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Cross-compile the MOST reader deck-most with the ID6 apps' MOST transport (third_party/id6-apps, MIT) and check every
# import against the car's libraries. Runs the host tests (reader/Makefile) first unless --no-test.
#   scripts/build-reader.sh [--no-test]      -> build/reader/deck-most
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
if [ "${1:-}" != "--inside" ]; then
    . "$ROOT/scripts/env.sh"
    need_image "$QNX_IMAGE_49"
    need_car_libs
    [ "${1:-}" = "--no-test" ] || make -C "$ROOT/reader" test
    mkdir -p "$ROOT/build/reader"
    exec docker run --rm --platform=linux/amd64 -v "$ROOT":/src -v "$(abspath "$CAR_LIBS")":/car:ro "$QNX_IMAGE_49" \
        sh /src/scripts/build-reader.sh --inside
fi

out=/src/build/reader; mkdir -p $out/link; C=/src/third_party/id6-apps/source/native/src/common
for pair in libm.so:libm.so.2 libsocket.so:libsocket.so.3; do ln -sf "/car/runtime/${pair#*:}" "$out/link/${pair%:*}"; done
arm-unknown-nto-qnx6.5.0eabi-gcc -std=c99 -O2 -Wall -Wextra -Werror -U_QNX_SOURCE -include stddef.h -I$C -I/src/src/app/wire \
    /src/reader/deck_most.c $C/gauge_core.c $C/diag_link.c $C/most/*.c -L$out/link -lm -lsocket -o $out/deck-most
arm-unknown-nto-qnx6.5.0eabi-strip $out/deck-most
cat /car/runtime/*.dynsyms | sed 's/@.*//' | sort -u > $out/avail
arm-unknown-nto-qnx6.5.0eabi-nm -D -u $out/deck-most | awk '$1=="U"{print $2}' | sed 's/@.*//' | sort -u > $out/imports
missing=$(comm -23 $out/imports $out/avail); [ -z "$missing" ] || { echo "NOT on the car: $missing"; exit 1; }
echo "deck-most: $(wc -l < $out/imports) imports, all in the car's libraries; NEEDED $(arm-unknown-nto-qnx6.5.0eabi-readelf -d $out/deck-most | sed -n 's/.*NEEDED.*\[\(.*\)\]/\1/p' | tr '\n' ' ')"

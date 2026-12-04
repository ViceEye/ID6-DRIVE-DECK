#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Cross-compile deck, deck-feed and deck-tests for the NBT Evo (QNX 6.5.0, armle-v7, Cortex-A15) and check every
# dynamic import against the car's libc, libm and libsocket.
#   scripts/build-qnx.sh            -> build/qnx/{deck,deck-feed,deck-tests}{,.stripped}
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
. "$ROOT/scripts/env.sh"
need_image "$QNX_IMAGE"
need_car_libs

docker run --rm --platform=linux/amd64 -v "$ROOT":/src -w /src "$QNX_IMAGE" sh -ec '
  # softfp: the float ABI of the libc on the car.
  flags="-march=armv7-a -mtune=cortex-a15 -mfpu=neon-vfpv4 -mfloat-abi=softfp"
  cmake -S . -B build/qnx -G Ninja -DCMAKE_TOOLCHAIN_FILE=/opt/qnx-cross/qnx-armv7.cmake -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_C_FLAGS="$flags" -DCMAKE_CXX_FLAGS="$flags" >/dev/null
  cmake --build build/qnx
  cd build/qnx
  for b in deck deck-feed deck-tests; do arm-unknown-nto-qnx6.5.0eabi-strip -o $b.stripped $b; done
  for b in deck deck-feed deck-tests; do
    echo "$b: NEEDED $(arm-unknown-nto-qnx6.5.0eabi-readelf -d $b | sed -n "s/.*NEEDED.*\[\(.*\)\]/\1/p" | tr "\n" " ")"
    arm-unknown-nto-qnx6.5.0eabi-nm -D -u $b | awk "\$1 == \"U\" {print \$2}" | sed "s/@.*//" | sort -u > $b.imports
  done
'

out="$ROOT/build/qnx"
r="$CAR_LIBS/runtime"
cat "$r/libc.so.3.dynsyms" "$r/libm.so.2.dynsyms" "$r/libsocket.so.3.dynsyms" | sed 's/@.*//' | sort -u > "$out/car-exports.txt"
fail=0
for b in deck deck-feed deck-tests; do
    missing=$(comm -23 "$out/$b.imports" "$out/car-exports.txt" || true)
    if [ -n "$missing" ]; then echo "$b: NOT on the car: $missing"; fail=1
    else echo "$b: all $(wc -l < "$out/$b.imports" | tr -d ' ') imports exist in the car's libc/libm/libsocket"; fi
done
[ $fail = 0 ] || exit 1
ls -l "$out"/deck.stripped "$out"/deck-feed.stripped "$out"/deck-tests.stripped

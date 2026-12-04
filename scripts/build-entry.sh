#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Build the iDrive entry plugin with GCC 4.9 (the head unit's C++ ABI) against the framework libraries copied from
# the car, and check that every import exists there.
#   scripts/build-entry.sh        -> build/entry/{F36Entry.xml,F36Entry.manifest,F36Entry_ALL_*.zip,out/libF36Entry.so}
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
if [ "${1:-}" != "--inside" ]; then
    . "$ROOT/scripts/env.sh"
    need_image "$QNX_IMAGE_49"
    need_car_libs
    mkdir -p "$ROOT/build/entry"
    c++ -std=gnu++98 -Wall -Wextra -Wno-format-security -Wno-format-extra-args "$ROOT/entry/test_logic.cpp" -o "$ROOT/build/entry/test_logic"
    "$ROOT/build/entry/test_logic"
    "$PYTHON" "$ROOT/entry/make_entry.py" "$ROOT/build/entry"
    exec docker run --rm --platform=linux/amd64 -v "$ROOT":/src -v "$(abspath "$CAR_LIBS")":/car:ro "$QNX_IMAGE_49" \
        sh /src/scripts/build-entry.sh --inside
fi

cd /src/build/entry; out=out; rm -rf "$out"; mkdir -p "$out/link"
for pair in libm.so:libm.so.2 libsocket.so:libsocket.so.3 libstdc++.so:libstdc++.so.6; do ln -sf "/car/runtime/${pair#*:}" "$out/link/${pair%:*}"; done
I=/src/third_party/id6-apps/source/native
arm-unknown-nto-qnx6.5.0eabi-g++ -std=gnu++98 -O2 -Wall -Wextra -Werror -fno-exceptions -fno-strict-aliasing -fPIC \
    -I$I/src/common -I$I/sdk -I/src/entry -I/src/src/platform -shared /src/entry/entry.cpp \
    /car/frameworks/libAppFramework.A.so /car/frameworks/libCoreFramework.A.so -L"$out/link" -lsocket -lm -lc \
    -Wl,--allow-shlib-undefined -Wl,-soname,libF36Entry.so -o "$out/libF36Entry.so"
cat /car/runtime/*.dynsyms /car/frameworks/*.dynsyms | sed 's/@.*//' | sort -u > "$out/avail"
arm-unknown-nto-qnx6.5.0eabi-nm -D -u "$out/libF36Entry.so" | awk '$1=="U"{print $2}' | sed 's/@.*//' | sort -u > "$out/imports"
missing=$(comm -23 "$out/imports" "$out/avail"); [ -z "$missing" ] || { echo "NOT on the car: $missing"; exit 1; }
arm-unknown-nto-qnx6.5.0eabi-readelf -V "$out/libF36Entry.so" | grep -E 'Name: (GLIBCXX|CXXABI)' && { echo "needs versioned C++ runtime symbols"; exit 1; } || true
echo "libF36Entry.so: $(wc -l < "$out/imports") imports, all in the car's libraries"

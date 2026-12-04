#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copy the head-unit libraries the build links against into $CAR_LIBS (frameworks/, runtime/), list each one's exported
# symbols (*.dynsyms), and list the installed plugins' Etch connector ids (the entry plugin's 108 must not clash).
# These are the car maker's and QNX's files: they stay on your machine and are never part of this repository.
# Read-only on the head unit (only uname, test, ls and cat). Needs a session: nbt-ssh/nbt-ssh.sh --bg.
#   scripts/fetch-car-libs.sh
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
. "$ROOT/scripts/env.sh"
tools=$NBT_TOOLS
run() { "$tools/nbt-run.sh" "$1" | tr -d '\r'; }

# SSH may land on either node. iDrive runs on hu-omap, reached from hu-jacinto as /net/hu-omap and `on -f hu-omap`.
node=$(run 'uname -n')
case "$node" in
    *omap*)    P= ; ON= ;;
    *jacinto*) P=/net/hu-omap ; ON='on -f hu-omap ' ;;
    *) echo "Unexpected node '$node'." >&2; exit 1 ;;
esac
echo "== session on $node${P:+ (reading hu-omap through $P)}"

# local name -> candidate locations on hu-omap, the first existing one wins
wanted=(
    "frameworks/libAppFramework.A.so /fs/sda0/opt/hmi/ID5/lib/libAppFramework.A.so /opt/hmi/ID5/lib/libAppFramework.A.so"
    "frameworks/libCoreFramework.A.so /fs/sda0/opt/hmi/ID5/lib/libCoreFramework.A.so /opt/hmi/ID5/lib/libCoreFramework.A.so"
    "runtime/libstdc++.so.6 /fs/sda0/lib/libstdc++.so.6 /usr/lib/libstdc++.so.6 /proc/boot/libstdc++.so.6"
    "runtime/libm.so.2 /fs/sda0/lib/libm.so.2 /proc/boot/libm.so.2"
    "runtime/libsocket.so.3 /fs/sda0/lib/libsocket.so.3 /proc/boot/libsocket.so.3"
    "runtime/libc.so.3 /boot/lib/libc.so.3 /proc/boot/libc.so.3"
)
mkdir -p "$CAR_LIBS/frameworks" "$CAR_LIBS/runtime"
echo "== copying (read only) into $CAR_LIBS"
for entry in "${wanted[@]}"; do
    set -- $entry
    name=$1; shift
    cands=""; for c in "$@"; do cands="$cands $P$c"; done
    found=$(run "for f in$cands; do test -f \$f && echo \$f && break; done; true" | head -1)
    [ -n "$found" ] || { echo "  $name: not found in $*" >&2; exit 1; }
    if [ -e "$CAR_LIBS/$name" ]; then echo "  $name: already here, kept"
    else "$tools/nbt-get.sh" "$found" "$CAR_LIBS/$name"; echo "  $name <- $found"; fi
    "$PYTHON" "$ROOT/scripts/elf_dynsyms.py" "$CAR_LIBS/$name" > "$CAR_LIBS/$name.dynsyms"
done

echo "== framework libraries (the pair this project was built and tested with: docs/build.md)"
for f in frameworks/libAppFramework.A.so frameworks/libCoreFramework.A.so; do
    sum=$(shasum -a 256 "$CAR_LIBS/$f" | awk '{print $1}')
    case "$sum" in
        057618b81375564f5255308a3c59111dd1e9eb57e43e38b7a858bff04ab41ce5|7c6ad2a7134adf8385435487301c88a192a0e8e3bf1bf5ae5c858eb4f92d8202)
            echo "  $f: the tested version ($sum)" ;;
        *) echo "  $f: NOT the tested version ($sum): the plugin ABI may differ, test in RAM first" ;;
    esac
done

echo "== installed plugins and their Etch connector ids (the entry plugin uses 108)"
# Cat the manifests in a shell on hu-omap (so the glob expands there) and parse them here.
run "${ON}sh -c 'for f in /opt/hmi/ID5/data/ro/Plugins/*/*.manifest /var/opt/hmi/data/ID5/Plugins/*/*.manifest; do test -f \$f && echo && echo ==FILE \$f && cat \$f; done; true'" \
    | awk '/^==FILE /{n=split($2,a,"/"); name=a[n-1]} /<type>Etch/{e=1} e && /<id>/{gsub(/[^0-9]/,""); print "  " $0 "  " name; e=0}' | sort -n

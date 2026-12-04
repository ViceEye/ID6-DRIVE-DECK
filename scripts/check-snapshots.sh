#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Render every snapshot state with the host build and compare the framebuffer hashes with tests/golden/snapshots.txt.
# The PNGs go to build/shots/.
#   scripts/check-snapshots.sh            compare
#   scripts/check-snapshots.sh --update   take the current hashes as the new golden ones (check the PNGs first)
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
deck=$ROOT/build/host/deck
[ -x "$deck" ] || { echo "Missing $deck: make host" >&2; exit 1; }
golden=$ROOT/tests/golden/snapshots.txt
now=$ROOT/build/shots/hashes.txt
mkdir -p "$ROOT/build/shots"
(cd "$ROOT" && "$deck" snapshots build/shots) | grep 'hash=' | awk '{print $1, $NF}' | sed 's/hash=//' > "$now"
if [ "${1:-}" = "--update" ]; then
    { grep '^#' "$golden"; cat "$now"; } > "$golden.new" && mv "$golden.new" "$golden"
    echo "golden hashes updated ($(wc -l < "$now" | tr -d ' ') states)"; exit 0
fi
if diff <(grep -v '^#' "$golden") "$now" >/dev/null 2>&1; then
    echo "snapshots: all $(wc -l < "$now" | tr -d ' ') states match tests/golden/snapshots.txt"
else
    echo "snapshots: DIFFERENT from tests/golden/snapshots.txt (PNGs in build/shots/):" >&2
    grep -v '^#' "$golden" | diff - "$now" >&2 || true
    exit 1
fi

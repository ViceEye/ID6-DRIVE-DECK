#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Measure the deck's CPU use in three cases, on the Mac or on the car:
#   A  no data                        -> must be ~0
#   B  identical frames at 10 Hz      -> must be ~0 (nothing displayed changes)
#   C  changing data at 5 Hz          -> the cost of redrawing what changed
# usage: scripts/idle_cpu_test.sh <build dir> [seconds per case]
B=${1:-build/host}; S=${2:-20}
DECK="$B/deck"; FEED="$B/deck-feed"
quit() { printf 'quit' | nc -u -w1 127.0.0.1 42892 >/dev/null 2>&1; }
run_case() {
  name=$1; shift
  "$DECK" run --sink null --log "$B/cpu-$name.log" &
  pid=$!
  sleep 1
  [ $# -gt 0 ] && "$@" >/dev/null 2>&1 &
  sleep "$S"
  quit; wait $pid
  echo "$name: $(grep '\[stats\]' "$B/cpu-$name.log" | tail -1)"
}
rm -f "$B"/cpu-*.log
run_case A-nodata
run_case B-static10hz "$FEED" --mode static --hz 10 --seconds "$S"
run_case C-drive5hz "$FEED" --mode drive --hz 5 --seconds "$S"

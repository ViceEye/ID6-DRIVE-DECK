#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Every test that runs on this machine (macOS or Linux), without a head unit or Docker:
#   deck        rasterizer coverage, incremental == full redraw, idle guarantees (deck-tests)
#   snapshots   every page's pixels against tests/golden/snapshots.txt
#   layer       LayerManager handling against a fake LayerManagerControl (layer-tests)
#   control     the control port the entry plugin talks to (tests/control_test.py)
#   entry       the entry plugin's decisions (entry/test_logic.cpp)
#   reader      the reader against the ID6 apps' fake MOST tunnel and DME (reader/Makefile)
#   e2e         deck + reader + fake DME together (tests/end_to_end.py)
#   install     install/install.sh against a make-believe head unit (install/test_install.py)
#   ssh         nbt-ssh/ with a fake docker (nbt-ssh/tests)
#   scripts/test.sh [name...]      default: all of them
set -uo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
. "$ROOT/scripts/env.sh"
B=$ROOT/build
all="deck snapshots layer control entry reader e2e install ssh"
want=${*:-$all}
failed=""

host_build() {
    [ -f "$B/host/build.ninja" ] || [ -f "$B/host/Makefile" ] || cmake -S "$ROOT" -B "$B/host" -G Ninja >/dev/null || return 1
    cmake --build "$B/host" >/dev/null
}
run() {
    local name=$1; shift
    echo "== $name"
    if "$@"; then echo "-- $name: ok"; else echo "-- $name: FAILED"; failed="$failed $name"; fi
}

host_build || { echo "host build failed"; exit 1; }
for t in $want; do
    case $t in
    deck)      run deck sh -c "cd '$ROOT' && '$B/host/deck-tests' ui-px | tail -4" ;;
    snapshots) run snapshots "$ROOT/scripts/check-snapshots.sh" ;;
    layer)     run layer sh -c "cd '$ROOT' && rm -rf '$B/layer-test' && mkdir -p '$B/layer-test' && '$B/host/layer-tests' '$ROOT/tests/fake_lmc.sh' '$B/layer-test' | tail -3" ;;
    control)   run control python3 -I "$ROOT/tests/control_test.py" "$B/host/deck" ;;
    entry)     run entry sh -c "mkdir -p '$B/entry' && c++ -std=gnu++98 -Wall -Wextra -Wno-format-security -Wno-format-extra-args '$ROOT/entry/test_logic.cpp' -o '$B/entry/test_logic' && '$B/entry/test_logic' | tail -2" ;;
    reader)    run reader make -s -C "$ROOT/reader" test ;;
    e2e)       run e2e sh -c "make -s -C '$ROOT/reader' '../build/reader/deck-most-host' && python3 -I '$ROOT/tests/end_to_end.py' '$B/host/deck' '$B/reader/deck-most-host' '$B/e2e'" ;;
    install)   run install python3 -I "$ROOT/install/test_install.py" ;;
    ssh)       run ssh sh -c "python3 -I '$ROOT/nbt-ssh/tests/test_nbtconf.py' 2>&1 | tail -3 && bash '$ROOT/nbt-ssh/tests/test_cli.sh' | tail -3" ;;
    *) echo "unknown test '$t' (known: $all)"; exit 2 ;;
    esac
done
if [ -n "$failed" ]; then echo "FAILED:$failed"; exit 1; fi
echo "all passed: $want"

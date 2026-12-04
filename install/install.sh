#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Try out and install Drive Deck on an NBT Evo head unit, one step at a time (docs/install.en.md, docs/install.md).
#
# SSH lands on hu-jacinto; iDrive and our programs run on hu-omap (`on -f hu-omap`, /net/hu-omap/...). Every step marked
# * changes the head unit or runs one of our programs there: read what it does, then run it again with --confirmed.
# Nothing is ever deleted outside /dev/shmem (RAM): old versions are moved aside to PluginStaging/.
# Needs a logged-in session: nbt-ssh/nbt-ssh.sh --bg.
#
#   install.sh check                 read only: session, package, free space, what is running and installed
#
#   Trial in hu-omap's /dev/shmem/f36t_* (RAM, gone after a restart; folders flattened to "__"); nothing is installed:
#   install.sh ram-put *             copy deck, deck-tests, deck-most, ui-px there; read back and compare
#   install.sh ram-test *            run deck-tests (drawing only, no window, no bus)
#   install.sh ram-idle *            run the deck without a window, 20 s each: no data / same data / moving data; prints CPU
#   install.sh ram-read [S] *        run the reader alone for S seconds (30): read-only MOST, prints the readings
#   install.sh ram-screen [S] *      OPENS THE WINDOW for S seconds (15, at most 120) with made-up moving data: surface 1290
#                                    goes first in layer 0x80000000 and comes off again at the end; prints LayerManager's view
#   install.sh ram-clean *           remove our files from /dev/shmem on both nodes
#
#   Installation (writes only below /var/opt/hmi/data/ID5):
#   install.sh stage *               the package into hu-jacinto's /dev/shmem (RAM only)
#   install.sh install *             copy to PluginStaging/, read back and compare with SHA256SUMS, then move into
#                                    Plugins/F36Entry and F36DeckUI (versions already there go to PluginStaging/*.prev-<time>)
#   install.sh restart *             restart iDrive (hu-omap reboots; log in again after about a minute)
#   install.sh log                   read only: our logs, ports, processes
#   install.sh uninstall *           move Plugins/F36Entry and F36DeckUI to PluginStaging/*.removed-<time> (then: restart)
#
# Settings (environment or local.env): NBT_TOOLS (default nbt-ssh/), DIST (default dist/, from `make package`),
# DECK_TESTS (default build/qnx/deck-tests.stripped, only for ram-put).
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
. "$ROOT/scripts/env.sh"
tools=$NBT_TOOLS
dist=${DIST:-$ROOT/dist}
deck_tests=${DECK_TESTS:-$ROOT/build/qnx/deck-tests.stripped}
B=/var/opt/hmi/data/ID5
S=/dev/shmem
T=/dev/shmem                             # on hu-omap: RAM, no folders; files here can be run
OMAP_DATA=/net/hu-omap/fs/sda1/opt/hmi/data/ID5
OMAP_RAM=/net/hu-omap/dev/shmem
LIBS=LD_LIBRARY_PATH=/lib:/usr/lib:/boot/lib:/opt/sys/lib
ENTRY="F36Entry.manifest F36Entry.xml F36Entry_ALL_Images.zip F36Entry_ALL_Texts.zip libF36Entry.so"
UI="deck deck-most deck.args ui-px/deck.rml ui-px/deck.rcss ui-px/fonts/FusionPixel-Deck.ttf ui-px/fonts/OFL.txt
    ui-px/fonts/LICENSE-ark-pixel-OFL.txt ui-px/fonts/LICENSE-cubic-11-OFL.txt ui-px/fonts/LICENSE-galmuri-LICENSE.txt"
TRIAL="deck deck-most deck-tests deck.rml deck.rcss fonts/FusionPixel-Deck.ttf"

step=${1:-help}
confirmed=0
for a in "$@"; do [ "$a" = --confirmed ] && confirmed=1; done
secs=${2:-}; case "$secs" in ''|--confirmed) secs="" ;; *[!0-9]*) echo "seconds: a number" >&2; exit 2 ;; esac

run()   { "$tools/nbt-run.sh" "$1" | tr -d '\r'; }            # read-only commands (nbt-run.sh refuses others)
write() { "$tools/nbt-run.sh" --write "$1" | tr -d '\r'; }
flat()  { echo "$1" | sed 's#/#__#g'; }
trial_source() {
    case "$1" in deck|deck-most) echo "$dist/F36DeckUI/$1" ;; deck-tests) echo "$deck_tests" ;; *) echo "$dist/F36DeckUI/ui-px/$1" ;; esac
}
need_confirmation() {
    [ $confirmed = 1 ] && return
    {
        echo "'$step' changes the head unit or runs a program on it. Read what it does (install/install.sh help,"
        echo "docs/install.en.md), then run it again with --confirmed."
        echo "「${step}」会改动车机或在车上运行程序。先看清它做什么（install/install.sh help、docs/install.md），再加 --confirmed 运行。"
    } >&2
    exit 3
}
on_jacinto() {
    node=$(run 'uname -n')
    [ "$node" = hu-jacinto ] || { echo "Expected the session on hu-jacinto, it is on '$node'." >&2; exit 1; }
}
package_ok() { (cd "$dist" && shasum -a 256 -c SHA256SUMS >/dev/null) || { echo "$dist does not match its SHA256SUMS: make package." >&2; exit 1; }; }
put() { "$tools/nbt-put.sh" "$1" "$S/$2"; }          # refuses to overwrite: ram-clean first if a run broke off
# verify <remote folder as seen from hu-jacinto> <local folder> file...
verify() {
    local remote=$1 base=$2 tmp f bad=0; shift 2
    tmp=$(mktemp -d "${TMPDIR:-/tmp}/deck-readback.XXXXXX")
    for f in "$@"; do
        mkdir -p "$tmp/$(dirname "$f")"
        "$tools/nbt-get.sh" "$remote/$f" "$tmp/$f" >/dev/null || { echo "cannot read back $f" >&2; bad=1; continue; }
        if cmp -s "$tmp/$f" "$base/$f"; then echo "same  $f"; else echo "DIFFERENT  $f" >&2; bad=1; fi
    done
    rm -rf "${tmp:?}"
    return $bad
}

case "$step" in
check)
    on_jacinto; package_ok
    echo "== SSH containers on this machine / the last commands sent to the car from here"
    docker ps --format '{{.Names}} {{.Status}}' 2>/dev/null | grep -i nbt || true
    ls -t "$tools"/logs/run-*.log 2>/dev/null | head -1 | xargs -I{} sh -c 'grep "^=====" {} | tail -3' || true
    run "on -f hu-omap sh -c 'uname -a; df -k /fs/sda1 2>&1; pidin info | grep Mem'; true"
    run "on -f hu-omap sh -c 'echo Plugins:; ls $B/Plugins; echo PluginStaging:; ls $B/PluginStaging; ls -ld $B/F36DeckUI 2>&1; ls /dev/shmem'; true"
    run "on -f hu-omap sh -c 'ls -l /dev/screen /lib/libscreen.so.1 /opt/sys/bin/LayerManagerControl 2>&1; ls -l /fs/sda1/dump 2>&1'; true"
    run "on -f hu-omap netstat -an -f inet" | grep -E '\.428[6-9][0-9]' || true
    run "on -f hu-omap pidin -F '%a %N' -p deck; on -f hu-omap pidin -F '%a %N' -p deck-most; true"
    run "ls $S | grep f36; true"
    ;;
ram-put)
    need_confirmation; on_jacinto; package_ok
    [ -f "$deck_tests" ] || { echo "Missing $deck_tests: scripts/build-qnx.sh" >&2; exit 1; }
    tmp=$(mktemp -d "${TMPDIR:-/tmp}/deck-trial.XXXXXX")
    mk=""; names=""
    for f in $TRIAL; do
        n=f36t_$(flat "$f"); names="$names $n"
        cp "$(trial_source "$f")" "$tmp/$n"
        put "$tmp/$n" "$n"
        mk="$mk on -f hu-omap cp /net/hu-jacinto$S/$n $T/$n || echo FAIL $f;"
    done
    write "$mk on -f hu-omap chmod 755 $T/f36t_deck $T/f36t_deck-tests $T/f36t_deck-most; echo chmod rc=\$?; on -f hu-omap sh -c 'ls -l $T | grep f36t'"
    verify "$OMAP_RAM" "$tmp" $names
    rm -rf "${tmp:?}"
    ;;
ram-test)
    need_confirmation; on_jacinto
    write "on -f hu-omap sh -c 'cd $T && ./f36t_deck-tests $T/f36t_ 2>&1; echo rc=\$?'; on -f hu-omap ls -l /fs/sda1/dump"
    ;;
ram-idle)
    need_confirmation; on_jacinto
    for feed in "" "--feed static --hz 10" "--feed drive --hz 5"; do
        echo "== ${feed:-no data}"
        write "on -f hu-omap sh -c 'cd $T && $LIBS ./f36t_deck run --sink null --ui $T/f36t_ --ctl 42990 --port 42991 --worker 42992 --seconds 20 $feed 2>&1; echo rc=\$?'"
    done
    ;;
ram-read)
    need_confirmation; on_jacinto
    write "on -f hu-omap sh -c 'cd $T && $LIBS ./f36t_deck-most --signals 0x7ffffff --print --seconds ${secs:-30} 2>&1; echo rc=\$?'"
    ;;
ram-screen)
    need_confirmation; on_jacinto
    n=${secs:-15}; [ "$n" -le 120 ] || { echo "at most 120 s" >&2; exit 2; }
    lm="$LIBS /opt/sys/bin/LayerManagerControl"
    write "on -f hu-omap sh -c 'cd $T && export $LIBS; echo == before; $lm get layer 0x80000000 2>&1 | grep order; ./f36t_deck run --sink screen --ui $T/f36t_ --ctl 42990 --port 42991 --worker 42992 --feed drive --hz 5 --seconds $n >$T/f36t_screen.log 2>&1 & sleep 5; echo == after 5 s; $lm get surface 1290 2>&1; $lm get layer 0x80000000 2>&1 | grep order; wait; echo == deck ended; cat $T/f36t_screen.log; ./f36t_deck layer-off 1290; $lm get layer 0x80000000 2>&1 | grep order; true'"
    ;;
ram-clean)
    need_confirmation; on_jacinto
    cmd="on -f hu-omap rm -f $T/f36t_screen.log;"             # hu-jacinto may lack rm and chmod: hu-omap does it
    for f in $TRIAL; do n=f36t_$(flat "$f"); cmd="$cmd on -f hu-omap rm -f $T/$n /net/hu-jacinto$S/$n;"; done
    for f in $ENTRY; do cmd="$cmd on -f hu-omap rm -f /net/hu-jacinto$S/f36e_$f;"; done
    for f in $UI; do cmd="$cmd on -f hu-omap rm -f /net/hu-jacinto$S/f36e_ui_$(flat "$f");"; done
    write "$cmd ls $S | grep f36; on -f hu-omap sh -c 'ls $T | grep f36'; true"
    ;;
stage)
    need_confirmation; on_jacinto; package_ok
    for f in $ENTRY; do put "$dist/F36Entry/$f" "f36e_$f"; done
    for f in $UI; do put "$dist/F36DeckUI/$f" "f36e_ui_$(flat "$f")"; done
    ;;
install)
    need_confirmation; on_jacinto; package_ok
    cmd=""
    for d in F36Entry F36DeckUI F36DeckUI/ui-px F36DeckUI/ui-px/fonts; do cmd="$cmd on -f hu-omap mkdir $B/PluginStaging/$d 2>/dev/null;"; done
    for f in $ENTRY; do cmd="$cmd on -f hu-omap cp /net/hu-jacinto$S/f36e_$f $B/PluginStaging/F36Entry/$f || echo FAIL $f;"; done
    for f in $UI; do cmd="$cmd on -f hu-omap cp /net/hu-jacinto$S/f36e_ui_$(flat "$f") $B/PluginStaging/F36DeckUI/$f || echo FAIL $f;"; done
    cmd="$cmd on -f hu-omap chmod 755 $B/PluginStaging/F36DeckUI/deck $B/PluginStaging/F36DeckUI/deck-most; echo chmod rc=\$?; on -f hu-omap ls -l $B/PluginStaging/F36Entry $B/PluginStaging/F36DeckUI"
    write "$cmd"
    if ! { verify "$OMAP_DATA/PluginStaging/F36Entry" "$dist/F36Entry" $ENTRY && verify "$OMAP_DATA/PluginStaging/F36DeckUI" "$dist/F36DeckUI" $UI; }; then
        echo "Read-back differs: left in PluginStaging, NOT moved into place." >&2; exit 4
    fi
    stamp=$(date +%Y%m%d-%H%M%S)
    move=""
    run "on -f hu-omap ls -d $B/F36DeckUI 2>/dev/null; true" | grep -q F36DeckUI && move="on -f hu-omap mv $B/F36DeckUI $B/PluginStaging/F36DeckUI.prev-$stamp &&"
    run "on -f hu-omap ls -d $B/Plugins/F36Entry 2>/dev/null; true" | grep -q F36Entry && move="$move on -f hu-omap mv $B/Plugins/F36Entry $B/PluginStaging/F36Entry.prev-$stamp &&"
    write "$move on -f hu-omap mv $B/PluginStaging/F36DeckUI $B/F36DeckUI && on -f hu-omap mv $B/PluginStaging/F36Entry $B/Plugins/F36Entry; echo mv rc=\$?; on -f hu-omap ls -l $B/Plugins $B/Plugins/F36Entry $B/F36DeckUI"
    echo "Installed. iDrive picks plugins up when it starts: install.sh restart --confirmed"
    ;;
restart)
    need_confirmation; on_jacinto
    write "on -f hu-omap sh -c '. /etc/profile >/dev/null 2>&1; OnOffDSICommander appreset; echo appreset rc=\$?' 2>&1"
    ;;
log)
    on_jacinto
    run "on -f hu-omap cat $B/F36Entry.log 2>&1; true"
    run "on -f hu-omap cat /dev/shmem/f36deck.log 2>&1; true"
    run "on -f hu-omap netstat -an -f inet" | grep -E '\.428[6-9][0-9]' || true
    run "on -f hu-omap pidin -p deck times; on -f hu-omap pidin -p deck-most times; on -f hu-omap ls -l /fs/sda1/dump; true"
    ;;
uninstall|rollback)
    need_confirmation; on_jacinto
    stamp=$(date +%Y%m%d-%H%M%S)
    write "on -f hu-omap mv $B/Plugins/F36Entry $B/PluginStaging/F36Entry.removed-$stamp; echo mv rc=\$?; on -f hu-omap mv $B/F36DeckUI $B/PluginStaging/F36DeckUI.removed-$stamp; echo mv rc=\$?; on -f hu-omap ls $B/Plugins $B/PluginStaging"
    echo "Moved aside. iDrive drops the entry at its next start: install.sh restart --confirmed"
    ;;
help|-h|--help)
    sed -n '3,30p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
*)
    sed -n '3,30p' "$0" | sed 's/^# \{0,1\}//'; exit 2 ;;
esac

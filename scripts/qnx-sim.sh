#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Run the QNX build on QNX 6.5.0 under QEMU (Cortex-A15, "virt" board), without the car: deck-tests, the three idle
# cases, layer-off against tests/fake_lmc.c, and the snapshots, whose hashes must match the host build's.
# io-pkt does not start on this board, so there are no sockets: the deck gets its frames from a thread (--feed).
# Emulated CPU time is not the car's: only the difference between cases A and B (idle or not) means something.
#   scripts/qnx-sim.sh            -> build/qnx-sim/serial.log, build/qnx-sim/report.txt
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
. "$ROOT/scripts/env.sh"
here=$ROOT
: "${QEMU_BIN:=$(command -v qemu-system-arm || true)}"
Q=${QNX_QEMU_BOOT:?set QNX_QEMU_BOOT to the tests/qemu folder of the qnx65-armv7-toolchain repository (local.env)}
img=$QNX_IMAGE
out="$here/build/qnx-sim"
[ -x "$QEMU_BIN" ] || { echo "no qemu-system-arm (set QEMU_BIN in local.env)"; exit 1; }
[ -f "$Q/startup-virt" ] || { echo "no QEMU boot files in $Q (QNX_QEMU_BOOT)"; exit 1; }
[ -f "$here/build/qnx/deck.stripped" ] || { echo "build first: scripts/build-qnx.sh"; exit 1; }
rm -rf "$out"; mkdir -p "$out/w/ui-px/fonts" "$out/fat"
cp "$Q/startup-virt" "$Q/libstartup.a" "$Q/devc-serdebug" "$out/w/"
for b in deck deck-tests deck-feed; do cp "$here/build/qnx/$b.stripped" "$out/w/$b"; done
cp "$here/tests/fake_lmc.c" "$out/w/"
cp "$here/ui-px/deck.rml" "$here/ui-px/deck.rcss" "$out/w/ui-px/"
cp "$here/ui-px/fonts/FusionPixel-Deck.ttf" "$out/w/ui-px/fonts/"

cat > "$out/w/sim.build" <<'BUILD'
[linker="(40;1;)qcc -bootstrap -nostdlib -Wl,--no-keep-memory -Vgcc_ntoarmv7%(m!=3,%(m!=6,%(e==0, -EL%)%(e==1, -EB%)%)%)%(h!=0, -Wl,-Ttext -Wl,0x%t%)%(d!=0, -Wl,-Tdata -Wl,0x%d%) -o%o %i %[M -L%^i -Wl,-uinit_%n -lmod_%n%] /w/libstartup.a -L/opt/qnx650/target/qnx6/armle-v7/lib -L/opt/qnx650/target/qnx6/armle-v7/usr/lib -llzo -lucl -ldrvr"]
[linker="(40;2;)cp %i %o"]
[image=0x40200000]
[virtual=armle-v7,raw] .bootstrap = {
    startup-virt -v -S
    PATH=:/proc/boot LD_LIBRARY_PATH=:/proc/boot procnto-smp -vvv
}
[+script] .script = {
    procmgr_symlink ../../proc/boot/libc.so.3 /usr/lib/ldqnx.so.2
    devc-serdebug -e -F -S
    waitfor /dev/ser1 4
    reopen /dev/ser1
    slogger
    pipe
    waitfor /dev/pipe 5
    display_msg "@@SIM-START@@"
    display_msg "@@SIM tests"
    deck-tests /deck/ui-px
    display_msg "@@SIM run A-nodata"
    deck run --sink null --ui /deck/ui-px --seconds 20
    display_msg "@@SIM run B-static10hz"
    deck run --sink null --ui /deck/ui-px --seconds 20 --feed static --hz 10
    display_msg "@@SIM run C-drive5hz"
    deck run --sink null --ui /deck/ui-px --seconds 20 --feed drive --hz 5
    display_msg "@@SIM layer-off"
    deck layer-off 1290 /proc/boot/fake-lmc
    deck layer-off 1290 /proc/boot/fake-lmc
    display_msg "@@SIM snapshots"
    deck snapshots /dev/shmem --ui /deck/ui-px --serial-png
    display_msg "@@SIM slog"
    sloginfo
    display_msg "@@SIM-END@@"
}
[type=link] /usr/lib/ldqnx.so.2=/proc/boot/libc.so.3
# data=copy: every start gets its own data segment; without it an IFS program can be started only once.
[data=copy]
[perms=+r,+x]
libc.so.3
libm.so.2
libsocket.so.3
procnto-smp
devc-serdebug
slogger
sloginfo
pipe
deck
deck-tests
deck-feed
fake-lmc
[perms=+r]
/deck/ui-px/deck.rml=/w/ui-px/deck.rml
/deck/ui-px/deck.rcss=/w/ui-px/deck.rcss
/deck/ui-px/fonts/FusionPixel-Deck.ttf=/w/ui-px/fonts/FusionPixel-Deck.ttf
BUILD

docker run --rm --platform=linux/amd64 -v "$out/w":/w -w /w "$img" sh -c '
T=/opt/qnx650/target/qnx6/armle-v7
arm-unknown-nto-qnx6.5.0eabi-gcc -O2 -o fake-lmc fake_lmc.c || exit 1
export MKIFS_PATH=/w:$T/boot/sys:$T/bin:$T/sbin:$T/lib:$T/usr/lib:$T/usr/sbin:$T/usr/bin
mkifs sim.build ifs.bin' > "$out/mkifs.log" 2>&1 || { echo "mkifs failed:"; tail -8 "$out/mkifs.log"; exit 1; }
mv "$out/w/ifs.bin" "$out/fat/"
ls -l "$out/fat/ifs.bin"

log="$out/serial.log"
: > "$log"
# u-boot reads from a FIFO; each command is sent only after its prompt has appeared.
fifo="$out/in.fifo"
mkfifo "$fifo"
"$QEMU_BIN" -M virt -m 512 -cpu cortex-a15 -bios "$Q/u-boot.bin" \
  -drive file=fat:rw:"$out/fat",format=raw,media=disk -nic none -display none -serial stdio < "$fifo" > "$log" 2>&1 &
qpid=$!
exec 3>"$fifo"
wait_for() { # pattern, count, seconds
  i=0
  while [ $i -lt $(( $3 * 10 )) ]; do
    n=$(grep -o "$1" "$log" 2>/dev/null | wc -l | tr -d ' ')
    [ "${n:-0}" -ge "$2" ] && return 0
    sleep 0.1; i=$((i + 1))
  done
  echo "u-boot: no '$1' (#$2) after $3 s"; return 1
}
wait_for 'Hit any key' 1 60 && printf ' ' >&3
wait_for '=>' 1 20
printf 'virtio scan\n' >&3; wait_for '=>' 2 20
printf 'fatload virtio 0:1 0x40200000 ifs.bin\n' >&3; wait_for '=>' 3 60
printf 'go 0x40200000\n' >&3
limit=${SIM_TIMEOUT:-1100}
t=0
while [ $t -lt "$limit" ]; do
  if grep -q '@@SIM-END@@' "$log"; then break; fi
  if ! kill -0 $qpid 2>/dev/null; then break; fi
  sleep 5; t=$((t + 5))
done
kill $qpid 2>/dev/null || true
exec 3>&-
wait 2>/dev/null || true

tr -d '\r' < "$log" | awk '/@@SIM-START@@/{on=1} on && !/^@@PNG/' > "$out/report.txt"
# Decode the PNGs printed over the serial line (deck snapshots --serial-png).
mkdir -p "$out/shots"
for n in $(tr -d '\r' < "$log" | awk '/^@@PNG-END /{print $2}'); do
  tr -d '\r' < "$log" | awk -v n="$n" '$1=="@@PNG" && $2==n {printf "%s", $3}' | base64 --decode > "$out/shots/$n.png" 2>/dev/null || true
done
ls "$out/shots" | wc -l | xargs echo "PNGs from QNX:"
if grep -q '@@SIM-END@@' "$log"; then echo "finished in ~${t}s"; else echo "did NOT finish (timeout ${limit}s or crash) - see $log"; fi
grep -E "terminated SIG|exited status=[1-9]" "$log" || true
cat "$out/report.txt" | grep -vE "^\[rml I\]|^\s*$" | head -80

grep 'hash=' "$out/report.txt" | awk '{print $1, $NF}' > "$out/qnx-hash.txt"
if [ -x "$here/build/host/deck" ]; then
  (cd "$here" && ./build/host/deck snapshots build/shots 2>/dev/null) | grep 'hash=' | awk '{print $1, $NF}' > "$out/mac-hash.txt"
  if diff "$out/mac-hash.txt" "$out/qnx-hash.txt" >/dev/null; then
    echo "snapshots: all $(wc -l < "$out/qnx-hash.txt" | tr -d ' ') hashes identical on the Mac and on QNX"
  else
    echo "snapshots: Mac and QNX DIFFER:"; diff "$out/mac-hash.txt" "$out/qnx-hash.txt" || true
  fi
fi

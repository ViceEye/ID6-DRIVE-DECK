#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Stand-in for /opt/sys/bin/LayerManagerControl, for tests/test_layer.cpp. State lives in $FAKE_LMC:
#   order            layer 0x80000000's surface render order, decimal ids separated by spaces
#   surf_<id>        present = surface <id> exists; lines "vis V", "dst x y w h", "src x y w h",
#                    "orig w h" (original size; 1120 424 when absent)
#   refuse           present = "set layer ... render order" is ignored
#   nolayer          present = "get layer" fails like an unknown layer
#   calls            every invocation, one per line
d=${FAKE_LMC:?}
echo "$*" >> "$d/calls"
field() { sed -n "s/^$1 //p" "$d/surf_$2" 2>/dev/null; }
put() { f="$d/surf_$1"; grep -v "^$2 " "$f" > "$f.new" 2>/dev/null; echo "$2 $3" >> "$f.new"; mv "$f.new" "$f"; }
case "$1 $2" in
"get layer")
    if [ -e "$d/nolayer" ] || [ "$3" != 0x80000000 ]; then echo "LayerManagerService returned: invalid arguments provided"; exit 1; fi
    printf 'layer 2147483648 (0x80000000)\n---------------------------------------\n- visibility:           1\n- surface render order: '
    for i in $(cat "$d/order"); do printf '%d(0x%x), ' "$i" "$i"; done
    printf '\n- on screen:            LayerManagerService returned: invalid arguments provided\n' ;;
"set layer")
    [ -e "$d/refuse" ] && exit 0
    shift 5; echo "$1" | tr ',' '\n' | while read -r h; do printf '%d ' "$h"; done > "$d/order" ;;
"get surface")
    [ -e "$d/surf_$3" ] || { echo "LayerManagerService returned: resource was not found"; exit 1; }
    v=$(field vis "$3"); o=$(field orig "$3"); o=${o:-1120 424}; set -- $(field dst "$3"); 
    printf 'surface\n- original size:      x=%s, y=%s\n- destination region: x=%s, y=%s, w=%s, h=%s\n- visibility:         %s\n- counters:           frame=3, draw=3, update=3\n- on layer:           \n' "${o% *}" "${o#* }" "${1:-0}" "${2:-0}" "${3:-0}" "${4:-0}" "${v:-0}" ;;
"set surface")
    [ -e "$d/surf_$3" ] || { echo "LayerManagerService returned: resource was not found"; exit 1; }
    case "$4" in
    visibility) put "$3" vis "$5" ;;
    destination) put "$3" dst "$6 $7 $8 $9" ;;
    source) put "$3" src "$6 $7 $8 $9" ;;
    esac ;;
*) echo "fake: $*"; exit 1 ;;
esac

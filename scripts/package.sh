#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Put the built pieces together the way the head unit gets them, with a SHA-256 list install/install.sh checks:
#   dist/F36Entry/    the iDrive plugin  -> /var/opt/hmi/data/ID5/Plugins/F36Entry
#   dist/F36DeckUI/   deck, deck-most, deck.args, ui-px/  -> /var/opt/hmi/data/ID5/F36DeckUI
#   dist/SHA256SUMS
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
. "$ROOT/scripts/env.sh"
case "$SPEED_UNIT" in kmh|mph) ;; *) echo "SPEED_UNIT must be kmh or mph, not '$SPEED_UNIT'" >&2; exit 2 ;; esac
B=$ROOT/build
for f in "$B/qnx/deck.stripped" "$B/reader/deck-most" "$B/entry/out/libF36Entry.so" "$B/entry/F36Entry.xml"; do
    [ -f "$f" ] || { echo "Missing $f: build first (make all)." >&2; exit 1; }
done
for f in "$ROOT"/src/*/*.cpp "$ROOT"/src/*/*.h "$ROOT"/src/main.cpp; do
    [ "$f" -ot "$B/qnx/deck.stripped" ] || { echo "$f is newer than build/qnx/deck: run scripts/build-qnx.sh." >&2; exit 1; }
done
[ "$ROOT/entry/entry.cpp" -ot "$B/entry/out/libF36Entry.so" ] || { echo "entry.cpp is newer than the plugin: run scripts/build-entry.sh." >&2; exit 1; }
[ "$ROOT/reader/deck_most.c" -ot "$B/reader/deck-most" ] || { echo "deck_most.c is newer than the reader: run scripts/build-reader.sh." >&2; exit 1; }

d=$ROOT/dist
rm -rf "$d"; mkdir -p "$d/F36Entry" "$d/F36DeckUI/ui-px/fonts"
cp "$B"/entry/F36Entry.xml "$B"/entry/F36Entry.manifest "$B"/entry/F36Entry_ALL_Images.zip "$B"/entry/F36Entry_ALL_Texts.zip \
   "$B/entry/out/libF36Entry.so" "$d/F36Entry/"
u=$d/F36DeckUI
cp "$B/qnx/deck.stripped" "$u/deck"; cp "$B/reader/deck-most" "$u/deck-most"; chmod 755 "$u/deck" "$u/deck-most"
printf -- '--speed %s\n' "$SPEED_UNIT" > "$u/deck.args"
cp "$ROOT/ui-px/deck.rml" "$ROOT/ui-px/deck.rcss" "$u/ui-px/"
cp "$ROOT/ui-px/fonts/FusionPixel-Deck.ttf" "$ROOT"/ui-px/fonts/*.txt "$u/ui-px/fonts/"   # the font and its licences
(cd "$d" && find . -type f ! -name SHA256SUMS | sort | xargs shasum -a 256 > SHA256SUMS)
echo "dist/: $(wc -l < "$d/SHA256SUMS" | tr -d ' ') files, speed unit $SPEED_UNIT"
ls -l "$d/F36Entry" "$d/F36DeckUI"

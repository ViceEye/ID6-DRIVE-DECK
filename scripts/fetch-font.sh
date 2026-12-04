#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Download the full Fusion Pixel font (about 49 MB, SHA-256 checked) into third_party/fusion-pixel/. Only `make font`
# needs it; building and installing do not.
#   scripts/fetch-font.sh
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
VERSION=2026.11.10
URL=https://github.com/TakWolf/fusion-pixel-font/releases/download/$VERSION/fusion-pixel-font-12px-proportional-ttf-v$VERSION.zip
ZIP_SHA256=aa6b4da3f80d95af45f41d74b37db0fa3a832d7f428adeb7234b4758d50bbae9
FONT=fusion-pixel-12px-proportional-zh_hans.ttf
FONT_SHA256=7e93fedda2c55bb37badb2262aaf43b08e3cb5976a0e3de2d90986ce59fe902e
out=$ROOT/third_party/fusion-pixel

if [ -f "$out/$FONT" ] && [ "$(shasum -a 256 "$out/$FONT" | awk '{print $1}')" = "$FONT_SHA256" ]; then
    echo "$out/$FONT is already here (Fusion Pixel $VERSION)"; exit 0
fi
tmp=$(mktemp -d "${TMPDIR:-/tmp}/fusion-pixel.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
echo "downloading Fusion Pixel $VERSION (about 49 MB) from github.com/TakWolf/fusion-pixel-font"
curl -fL --proto '=https' -o "$tmp/font.zip" "$URL"
[ "$(shasum -a 256 "$tmp/font.zip" | awk '{print $1}')" = "$ZIP_SHA256" ] || { echo "archive SHA-256 does not match" >&2; exit 1; }
entry=$(unzip -Z1 "$tmp/font.zip" | grep "/$FONT\$\|^$FONT\$" | head -1)
[ -n "$entry" ] || { echo "$FONT not in the archive" >&2; exit 1; }
mkdir -p "$tmp/x" "$out"
unzip -q -j "$tmp/font.zip" "$entry" -d "$tmp/x"
unzip -Z1 "$tmp/font.zip" | grep -i '\.txt$' | while read -r t; do unzip -q -j -o "$tmp/font.zip" "$t" -d "$tmp/x"; done
[ "$(shasum -a 256 "$tmp/x/$FONT" | awk '{print $1}')" = "$FONT_SHA256" ] || { echo "$FONT SHA-256 does not match" >&2; exit 1; }
cp "$tmp"/x/* "$out/"
echo "Fusion Pixel $VERSION -> $out"; ls "$out"

#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Re-cut ui-px/fonts/FusionPixel-Deck.ttf to the characters the UI can show (needs fontTools).
# Run it after changing any text in ui-px/ or src/, then: make snapshots.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
. "$ROOT/scripts/env.sh"
[ -f "$ROOT/third_party/fusion-pixel/fusion-pixel-12px-proportional-zh_hans.ttf" ] || {
    echo "The full Fusion Pixel font is not here. Download it first (about 49 MB): scripts/fetch-font.sh" >&2; exit 1; }
exec "$PYTHON" "$ROOT/tools/make_font_px.py"

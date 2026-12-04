#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Subset Fusion Pixel 12px (proportional, zh_hans; third_party/fusion-pixel, OFL) to the characters the UI can show.

Collects the characters of ui-px/*.rml|rcss, the string literals in src/, printable ASCII and a few symbols, and
writes ui-px/fonts/FusionPixel-Deck.ttf plus the font's licence files. Characters the font does not have are listed;
the UI must not use them.

    scripts/make-font.sh        (runs this file with the Python from local.env; needs fontTools)
"""
import pathlib, re, subprocess, sys
from fontTools.ttLib import TTFont

root = pathlib.Path(__file__).resolve().parent.parent
src_font = root / "third_party" / "fusion-pixel" / "fusion-pixel-12px-proportional-zh_hans.ttf"
chars = set(chr(c) for c in range(0x20, 0x7F))
chars |= set("　…·—°λ±×÷→←↑↓《》「」（），。：；！？、●○")
for p in list((root / "ui-px").glob("*.rml")) + list((root / "ui-px").glob("*.rcss")):
    chars |= set(p.read_text(encoding="utf-8"))
for p in (root / "src").rglob("*"):
    if p.suffix in (".cpp", ".h"):
        for lit in re.findall(r'"((?:[^"\\]|\\.)*)"', p.read_text(encoding="utf-8")):
            chars |= set(lit)
chars = {c for c in chars if c >= " "}
cmap = TTFont(src_font).getBestCmap()
missing = sorted(c for c in chars if ord(c) not in cmap)
have = {c for c in chars if ord(c) in cmap}
txt = root / "build" / "font-chars-px.txt"
txt.parent.mkdir(exist_ok=True)
txt.write_text("".join(sorted(have)), encoding="utf-8")
out = root / "ui-px" / "fonts" / "FusionPixel-Deck.ttf"
out.parent.mkdir(parents=True, exist_ok=True)
subprocess.check_call(
    [
        sys.executable,
        "-m",
        "fontTools.subset",
        str(src_font),
        f"--text-file={txt}",
        f"--output-file={out}",
        "--layout-features=kern",
        "--name-IDs=*",
        "--name-languages=*",
        "--notdef-outline",
    ]
)
for lic in (root / "third_party" / "fusion-pixel").glob("*.txt"):
    (out.parent / lic.name).write_bytes(lic.read_bytes())
print(f"{out.name}: {out.stat().st_size} bytes, {len(have)} characters; not in the font: {''.join(missing) or 'none'}")

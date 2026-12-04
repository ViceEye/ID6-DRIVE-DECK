#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes the entry plugin's description XML, manifest and text / image archives to OUT (default build/entry).

    make_entry.py [OUT]

The HMI refuses an XML over 240,000 bytes and archives over 1,024,000. Zip entries have fixed timestamps, so the
output is reproducible."""
import io
import sys
import zipfile
from pathlib import Path
from xml.etree import ElementTree as ET
from PIL import Image

# Etch connector id: unique among installed plugins (scripts/fetch-car-libs.sh lists them).
APP, CONNECTOR = "F36Entry", 108
BUTTONS, CENTER = 55, 27  # must match entry_logic.h
OUT = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parent.parent / "build" / "entry"

root = ET.Element("pluginApps")
app = ET.SubElement(root, "pluginApp", applicationType="VehicleInformation", applicationWeight="218", text="Drive Deck")
entry = ET.SubElement(app, "entryButton", id="1", action="10")
ET.SubElement(ET.SubElement(entry, "properties"), "property", id="23", value="2")
actions, models, events, states = (ET.SubElement(app, t) for t in ("actions", "models", "events", "hmiStates"))
ET.SubElement(actions, "hmiAction", id="10", target="100")
for m in (3001, 3002, 3003):  # row text (empty), option entry, message under the deck
    ET.SubElement(models, "raDataModel", id=str(m), modelType="Richtext")
for i in range(BUTTONS):  # 500 push, 600 focus on the base page, 800 focus on the guard page
    for a in (500, 600, 800):
        ET.SubElement(actions, "raAction", id=str(a + i))
# The option entry tells the plugin (700) and opens the guard page itself: a focusEvent cannot leave iDrive's option menu.
combined = ET.SubElement(ET.SubElement(actions, "combinedAction", id="710"), "actions")
ET.SubElement(combined, "raAction", id="700")
ET.SubElement(combined, "hmiAction", id="711", target="101")


def place(el, x, y, w, h, *more):
    p = ET.SubElement(el, "properties")
    for i, v in [(20, x), (21, y), (9, w), (10, h), *more]:
        ET.SubElement(p, "property", id=str(i), value=str(v))


def page(state, first, select, **attrs):
    """One page: the message under the deck, the knob's button row and our entry in iDrive's option menu. The row is
    below the visible area (which ends at y 477): never seen, still focusable."""
    st = ET.SubElement(states, "hmiState", id=str(state), **attrs)
    comps = ET.SubElement(st, "components")
    place(ET.SubElement(comps, "label", id=str(first), model="3003"), 24, 180, 1200, 60, (2, "false"))
    for i in range(BUTTONS):
        place(
            ET.SubElement(
                comps,
                "button",
                id=str(first + 1 + i),
                action=str(500 + i),
                selectAction=str(select + i),
                model="3001",
                text="",
            ),
            10 + i * 22,
            700,
            20,
            40,
        )
    opt = ET.SubElement(st, "optionComponents")
    ET.SubElement(opt, "button", id=str(first + 90), action="710", model="3002", text="Settings")


page(100, 1000, 600, text="Drive Deck")
page(101, 1200, 800, parentId="100", text="Drive Deck")
ET.SubElement(events, "focusEvent", id="70", target="101")
ET.SubElement(events, "focusEvent", id="80", target=str(1001 + CENTER))
ET.SubElement(events, "focusEvent", id="81", target=str(1201 + CENTER))

OUT.mkdir(parents=True, exist_ok=True)
ET.indent(root, space="")
ET.ElementTree(root).write(OUT / f"{APP}.xml", encoding="utf-8", xml_declaration=True)
(OUT / f"{APP}.manifest").write_text(
    f"""<?xml version="1.0" encoding="UTF-8"?>
<plugin>
  <name>{APP}</name>
  <type>App</type>
  <file>{{pluginDir}}/{APP}</file>
  <config>
    <autoStart>yes</autoStart>
    <dependencies><pluginAppConnector>
      <type>Etch</type><id>{CONNECTOR}</id><asyncCallbacks>yes</asyncCallbacks>
    </pluginAppConnector></dependencies>
    <parameters><DescFile>{{pluginDir}}/{APP}.xml</DescFile><TextDBFile>{{pluginDir}}/{APP}_ALL_Texts.zip</TextDBFile><ImageDBFile>{{pluginDir}}/{APP}_ALL_Images.zip</ImageDBFile></parameters>
  </config>
</plugin>
"""
)
with zipfile.ZipFile(OUT / f"{APP}_ALL_Images.zip", "w", zipfile.ZIP_DEFLATED) as z:
    b = io.BytesIO()
    Image.new("RGBA", (1, 1), (0, 0, 0, 0)).save(b, "PNG")
    z.writestr(zipfile.ZipInfo("55000.png"), b.getvalue(), zipfile.ZIP_DEFLATED)
with zipfile.ZipFile(OUT / f"{APP}_ALL_Texts.zip", "w", zipfile.ZIP_DEFLATED) as z:
    for lang in (
        "de en-UK en-US es-ES es-US fr-FR fr-CA it pt ru pl hu nl sv da no fi cs sk sl tr el ro ja ko ar zh zh-CN "
        "zh-cn zh-HK zh-TW zh-tw en en-GB de-DE"
    ).split():
        z.writestr(zipfile.ZipInfo(f"{lang}.txt"), f"100000={lang}\n1=Drive Deck\n", zipfile.ZIP_DEFLATED)
size = (OUT / f"{APP}.xml").stat().st_size
assert size <= 220_000
assert all(p.stat().st_size <= 1_000_000 for p in OUT.glob("*.zip"))
print("XML", size, "bytes,", BUTTONS, "buttons")

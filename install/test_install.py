#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Rehearse install.sh against a make-believe head unit: the real read-only filter of nbt-ssh/nbt-run.sh, real file
operations in a temporary folder, a stand-in package and stubs for our programs. Nothing here talks to a car."""
import hashlib, os, re, shutil, stat, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(HERE + "/..")
R = tempfile.mkdtemp(prefix="fakecar.")
T = R + "/tools"
os.makedirs(T + "/logs")
# A stand-in package with the layout of `make package`.
DIST = R + "/dist"
PACKAGE = [
    "F36Entry/" + f
    for f in (
        "F36Entry.manifest",
        "F36Entry.xml",
        "F36Entry_ALL_Images.zip",
        "F36Entry_ALL_Texts.zip",
        "libF36Entry.so",
    )
] + [
    "F36DeckUI/" + f
    for f in (
        "deck",
        "deck-most",
        "deck.args",
        "ui-px/deck.rml",
        "ui-px/deck.rcss",
        "ui-px/fonts/FusionPixel-Deck.ttf",
        "ui-px/fonts/OFL.txt",
        "ui-px/fonts/LICENSE-ark-pixel-OFL.txt",
        "ui-px/fonts/LICENSE-cubic-11-OFL.txt",
        "ui-px/fonts/LICENSE-galmuri-LICENSE.txt",
    )
]
sums = []
for f in PACKAGE:
    os.makedirs(os.path.dirname(f"{DIST}/{f}"), exist_ok=True)
    data = f"stand-in {f}\n".encode()
    open(f"{DIST}/{f}", "wb").write(data)
    sums.append(f"{hashlib.sha256(data).hexdigest()}  ./{f}")
open(DIST + "/SHA256SUMS", "w").write("\n".join(sorted(sums, key=lambda l: l.split()[1])) + "\n")
DECK_TESTS = R + "/deck-tests.stripped"
open(DECK_TESTS, "w").write("stand-in deck-tests\n")
for d in (
    "omap/var/opt/hmi/data/ID5/Plugins/BoostDeck",
    "omap/var/opt/hmi/data/ID5/PluginStaging",
    "omap/var/dump",
    "omap/ram",
    "omap/shm",
    "jac/shm",
    "bin",
):
    os.makedirs(f"{R}/{d}")
open(R + "/jac/shm/system", "w").close()
open(R + "/omap/shm/system", "w").close()
FILTER = re.search(r"grep -Eq '(.*)'; then", open(ROOT + "/nbt-ssh/nbt-run.sh").read()).group(1)


def sh(name, body, where=T):
    p = f"{where}/{name}"
    open(p, "w").write("#!/bin/bash\n" + body)
    os.chmod(p, 0o755)


sh("on", 'shift 2; OMAP=1 exec "$@"\n', R + "/bin")
sh("uname", '[ "${OMAP:-}" = 1 ] && echo hu-omap || echo hu-jacinto\n', R + "/bin")
for n in ("pidin", "netstat", "df", "OnOffDSICommander"):
    sh(n, f'echo "[{n} $*]"\n', R + "/bin")
sh("LMC", 'echo "[LayerManagerControl $*]"\n', R + "/bin")
open(R + "/translate.py", "w").write(
    f"""
import sys
R = {R!r}; s = sys.stdin.read()
for a, b in (('/net/hu-omap/fs/sda1', R + '/omap/var'), ('/net/hu-omap/dev/shmem', R + '/omap/shm'), ('/net/hu-jacinto/dev/shmem', R + '/jac/shm'),
             ('/opt/sys/bin/LayerManagerControl', R + '/bin/LMC'), ('/fs/sda1/dump', R + '/omap/var/dump'),
             ('/var/opt/hmi', R + '/omap/var/opt/hmi'), ('/dev/shmem', R + '/@NODE@/shm')):
    s = s.replace(a, '\\0' + b.replace('/', '\\1')) if False else s.replace(a, b.replace('/', chr(1)))
s = s.replace(chr(1), '/')
import re
# a command after `on -f hu-omap` sees hu-omap's /dev/shmem, the rest of the line hu-jacinto's
out = []
for part in re.split(r'(?=on -f hu-omap)', s):
    out.append(part.replace('@NODE@', 'omap' if part.startswith('on -f hu-omap') else 'jac'))
print(''.join(out), end='')
"""
)
sh(
    "nbt-run.sh",
    f"""w=0; [ "$1" = --write ] && {{ w=1; shift; }}
if [ $w = 0 ]; then
  s=$(printf '%s' "$1" | sed -E 's#[0-9]*>[[:space:]]*/dev/null##g; s#[0-9]*>&[0-9]##g')
  printf '%s' "$s" | grep -Eq '{FILTER}' && {{ echo "Refused: $1" >&2; exit 3; }}
fi
echo "$w $1" >> {R}/commands
c=$(printf '%s' "$1" | /usr/bin/python3 {R}/translate.py); PATH={R}/bin:$PATH sh -c "$c"
""",
)
sh(
    "nbt-put.sh",
    f'd=$(echo "$2" | /usr/bin/python3 {R}/translate.py); [ ! -e "$d" ] || {{ echo "Refused: exists $2" >&2; exit 1; }}; cp "$1" "$d"; [ "${{CORRUPT:-}}" = "$(basename "$2")" ] && printf x >> "$d"; echo "put $2"\n',
)
sh("nbt-get.sh", f's=$(echo "$1" | /usr/bin/python3 {R}/translate.py); [ ! -e "$2" ] || exit 1; cp "$s" "$2"\n')
bad = []


def step(*a, rc=0, env=None, **kw):
    p = subprocess.run(
        [HERE + "/install.sh", *a],
        capture_output=True,
        text=True,
        env=dict(os.environ, NBT_TOOLS=T, DIST=DIST, DECK_TESTS=DECK_TESTS, **(env or {})),
    )
    out = p.stdout + p.stderr
    ok = (
        p.returncode == rc
        and all(x in out for x in kw.get("has", ()))
        and not any(x in out for x in kw.get("hasnot", ("FAIL", "DIFFERENT")))
    )
    print("ok  " if ok else "FAIL", " ".join(a), f"rc={p.returncode}")
    bad.append(not ok)
    if not ok:
        print(out)
    return out


def check(name, ok):
    print("ok  " if ok else "FAIL", name)
    bad.append(not ok)


D = f"{R}/omap/var/opt/hmi/data/ID5"
for s in (
    "ram-put",
    "ram-test",
    "ram-idle",
    "ram-read",
    "ram-screen",
    "ram-clean",
    "stage",
    "install",
    "restart",
    "uninstall",
    "rollback",
):
    step(s, rc=3, has=["--confirmed"])
step("help", has=["install.sh check", "uninstall"])
check("nothing was sent without --confirmed", not os.path.exists(R + "/commands"))
step("check", has=["BoostDeck"])
check("check sends only read-only commands", all(l[0] == "0" for l in open(R + "/commands") if l[:2] in ("0 ", "1 ")))
step(
    "ram-put",
    "--confirmed",
    has=["same  f36t_deck", "same  f36t_fonts__FusionPixel-Deck.ttf", "same  f36t_deck-tests", "chmod rc=0"],
)
for n, b in (
    ("deck-tests", 'echo "stub deck-tests $*"; echo "all tests passed"'),
    ("deck", 'echo "stub deck $*"'),
    ("deck-most", 'echo "stub deck-most $*"'),
):
    sh("f36t_" + n, b + "\n", R + "/omap/shm")
step("ram-test", "--confirmed", has=["all tests passed", "rc=0"])
step("ram-idle", "--confirmed", has=["--sink null", "--feed static", "--feed drive --hz 5"])
step("ram-read", "20", "--confirmed", has=["--signals 0x7ffffff --print --seconds 20"])
step("ram-read", "x", "--confirmed", rc=2)
step(
    "ram-screen",
    "--confirmed",
    has=[
        "--sink screen",
        "--seconds 15",
        "get surface 1290",
        "deck ended",
        "layer-off 1290",
        "== before",
        "== after 5 s",
    ],
)
step("ram-screen", "500", "--confirmed", rc=2)
check(
    "the window is never opened without an end",
    all("--seconds" in l for l in open(R + "/commands") if "--sink screen" in l),
)
step("ram-put", "--confirmed", rc=1, has=["Refused: exists"])
step("ram-clean", "--confirmed")
check(
    "RAM copies gone, others kept",
    os.listdir(R + "/omap/shm") == ["system"] and os.listdir(R + "/jac/shm") == ["system"],
)
step("stage", "--confirmed", env={"CORRUPT": "f36e_ui_deck"})
step("install", "--confirmed", rc=4, has=["DIFFERENT  deck", "NOT moved"], hasnot=["FAIL"])
check(
    "a damaged copy is not installed",
    not os.path.exists(D + "/F36DeckUI") and not os.path.exists(D + "/Plugins/F36Entry"),
)
step("ram-clean", "--confirmed", hasnot=[])
shutil.move(D + "/PluginStaging/F36Entry", R + "/old1")
shutil.move(D + "/PluginStaging/F36DeckUI", R + "/old2")
step("stage", "--confirmed")
step("install", "--confirmed", has=["mv rc=0", "same  deck-most", "same  libF36Entry.so"])


def installed():
    return sorted(
        os.path.relpath(os.path.join(a, f), D) for a, _, fs in os.walk(D) for f in fs if "PluginStaging" not in a
    )


files = installed()
check(
    "installed files: " + str(len(files)),
    len(files) == 15
    and "F36DeckUI/ui-px/fonts/FusionPixel-Deck.ttf" in files
    and "Plugins/F36Entry/libF36Entry.so" in files
    and "F36DeckUI/deck.args" in files,
)
check(
    "the programs may be run",
    os.stat(D + "/F36DeckUI/deck").st_mode & stat.S_IXUSR
    and os.stat(D + "/F36DeckUI/deck-most").st_mode & stat.S_IXUSR,
)
step("ram-clean", "--confirmed", hasnot=[])
step("stage", "--confirmed")
step("install", "--confirmed", has=["mv rc=0"])
check(
    "the old version was kept aside",
    sum(".prev-" in x for x in os.listdir(D + "/PluginStaging")) == 2 and installed() == files,
)
step("log", has=["pidin -p deck times"])
step("restart", "--confirmed", has=["OnOffDSICommander appreset"], hasnot=[])
step("uninstall", "--confirmed", has=["mv rc=0"])
check(
    "uninstall moves, deletes nothing",
    installed() == []
    and sum(".removed-" in x for x in os.listdir(D + "/PluginStaging")) == 2
    and os.path.exists(D + "/Plugins/BoostDeck"),
)
outside = [
    l
    for l in open(R + "/commands")
    if l.startswith("1 ")
    and re.search(r"(mv|cp|mkdir|rm|chmod)[^;]*\s/(?!var/opt/hmi/data/ID5|dev/shmem|net/hu-jacinto/dev/shmem)", l)
]
check("writes only in ID5 and /dev/shmem", not outside)
if outside:
    print(outside[:2])
shutil.rmtree(R)
sys.exit(any(bad))

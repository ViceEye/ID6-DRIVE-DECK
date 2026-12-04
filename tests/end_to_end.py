#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Front end + reader + fake DME on the Mac: the wish reaches a reader that starts late or is restarted, follows the page,
and stops when hidden. end_to_end.py <deck> <deck-most-host> <out dir>"""
import os, re, socket, subprocess, sys, time

deck, reader, out = sys.argv[1:4]
os.makedirs(out, exist_ok=True)
d = subprocess.Popen(
    [deck, "run", "--sink", "null", "--ctl", "42996"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL
)
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.connect(("127.0.0.1", 42996))


def cmd(*words):
    for w in words:
        s.send(w.encode())
        time.sleep(0.15)


def start():
    return subprocess.Popen(
        [reader, "--seconds", "60", "--trace"],
        env=dict(os.environ, ID6_FAKE_MOST="up", ID6_FAKE_MOST_DELAY_MS="70"),
        stderr=subprocess.PIPE,
        text=True,
    )


def stop(p):
    p.terminate()
    err = p.communicate(timeout=25)[1]
    return [m[1] for m in re.findall(r"^req (\w\w) (\w{6})", err, re.M)]


bad = []


def check(name, ok, info=""):
    print("ok  " if ok else "FAIL", name, info)
    bad.append(not ok)


time.sleep(2)  # the reader starts long after the front end asked
r = start()
time.sleep(6)
cmd("snap " + out + "/overview.png")
q = stop(r)
check("overview: reader started late", {"010C00", "224205", "015C00"} <= set(q), len(q))
r = start()
time.sleep(2)
cmd("right", "press")
time.sleep(4)
cmd("snap " + out + "/engine.png")
cmd("right", "press")
time.sleep(5)
cmd("snap " + out + "/fuel.png")
q = stop(r)
check("restarted; engine and fuel pages", {"016200", "019D00", "225889", "22D11F", "22D126"} <= set(q), sorted(set(q)))
cmd("right", "press")
r = start()
time.sleep(4)
cmd("snap " + out + "/dynamics.png")
q = stop(r)
dyn = {
    "010D00",
    "22DA27",
    "22DA2C",
    "22DABC",
    "22DB57",
    "22DBD9",
    "22DBDA",
    "22DBDB",
}
check("dynamics: speed, gear, pedal, steering, yaw, G", set(q) == dyn, sorted(set(q)))
cmd("right", "press")
r = start()
time.sleep(4)
cmd("right")
cmd("right")
time.sleep(0.2)
cmd("snap " + out + "/diag.png")
cmd("right", "press")
time.sleep(3)
cmd("snap " + out + "/diag-codes.png")
q = stop(r)
check("diagnostics: battery, gearbox oil", {"014200", "22DA12"} <= set(q), sorted(set(q)))
check("fault codes only after a push", q.count("1902AF") == 1, q.count("1902AF"))
cmd("hide")
r = start()
time.sleep(3)
q = stop(r)
check("hidden: nothing is read", not q, len(q))
s.send(b"quit")
d.wait(timeout=10)
sys.exit(any(bad))

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Run the host build against the ID6 fake MOST tunnel and check frames and requests. reader_test.py <binary>"""
import os, re, socket, struct, subprocess, sys, time

KEYS = [
    "oilT",
    "coolant",
    "iat",
    "boost",
    "rpm",
    "power",
    "torque",
    "load",
    "pedal",
    "timing",
    "oilP",
    "rail",
    "lambda",
    "stft",
    "ltft",
    "frate",
    "avgCons",
    "range",
    "fuelL",
    "speed",
    "volt",
    "steer",
    "yaw",
    "gLong",
    "gLat",
    "gear",
    "transT",
]
FMT = "<IIQIIII27d27QiI6s2s"
problems = []


def check(name, ok, info=""):
    print(("ok   " if ok else "FAIL ") + name, info)
    if not ok:
        problems.append(name)


def run(want, seconds, fake="", codes=0, quiet_first=0.0):
    front = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    front.bind(("127.0.0.1", 42897))
    front.settimeout(0.2)
    mask = sum(1 << KEYS.index(k) for k in want)
    p = subprocess.Popen(
        [sys.argv[1], "--seconds", str(seconds), "--trace"],
        env=dict(os.environ, ID6_FAKE_MOST="up", DECK_FAKE=fake, ID6_FAKE_MOST_DELAY_MS="70"),
        stderr=subprocess.PIPE,
        text=True,
    )
    frames, t0 = [], time.time()
    sent = 0
    while p.poll() is None and time.time() - t0 < seconds + 20:
        if time.time() - t0 >= quiet_first and time.time() - sent > 1:
            front.sendto(struct.pack("<III", 0x46333657, mask, codes), ("127.0.0.1", 42898))
            sent = time.time()
        try:
            d = front.recv(2048)
        except socket.timeout:
            continue
        assert len(d) == struct.calcsize(FMT), len(d)
        frames.append((time.time() - t0, struct.unpack(FMT, d)))
    err = p.communicate(timeout=20)[1]
    front.close()
    reqs = re.findall(r"^req (\w\w) (\w{6}) -> (-?\d+)", err, re.M)
    f = frames[-1][1] if frames else None
    vals = {k: f[7 + i] for i, k in enumerate(KEYS) if f and f[5] >> i & 1}
    return frames, vals, reqs, p.returncode, err, mask


EVERY = [k for k in KEYS]
fr, v, rq, rc, err, mask = run(EVERY, 12)
print("    ", {k: round(x, 2) for k, x in v.items()})
expect = dict(
    oilT=108,
    coolant=33.25,
    rpm=1726,
    load=38 * 100 / 255,
    pedal=42,
    avgCons=10.10,
    range=87,
    stft=1.5625,
    frate=2 * 3600 / 745,
    fuelL=973 / 128,
    yaw=1.5,
    gLat=0.02,
    steer=18.03,
    gear=12,
    speed=60,
    volt=13.78,
    torque=57.76,
    power=57.76 * 1726 / 9549,
    transT=81,
)
for k, x in expect.items():
    check(f"{k} = {x:.2f}", k in v and abs(v[k] - x) < 0.02, v.get(k))
for k in ("iat", "boost", "timing", "oilP", "rail", "lambda"):
    check(f"{k} read", k in v, round(v.get(k, -999), 3))
check("ltft FF is no value", "ltft" not in v)
check("longitudinal G marked not plausible: no value", "gLong" not in v)
check(
    "only services 22 and 01, never the VIN",
    {r[1][:2] for r in rq} <= {"22", "01"} and not any(r[1] == "22F190" for r in rq),
)
UNIT = {
    "22DA12": "18",
    "22DA2C": "18",
    "22DA27": "18",
    "22D126": "60",
    "22D11F": "60",
    "22DBD9": "1C",
    "22DBDA": "1C",
    "22DBDB": "1C",
    "22DB57": "30",
    "22DABC": "40",
}
check(
    "gearbox / cluster DIDs asked of 18 / 60, the rest of the DME",
    all({r[0] for r in rq if r[1] == d} == {u} for d, u in UNIT.items())
    and {r[0] for r in rq if r[1] not in UNIT} == {"12"},
    sorted({(r[0], r[1]) for r in rq if r[0] != "12"}),
)
check(
    "D126 asked once for both values, P49 and P2F not needed",
    "avgCons" in v and "range" in v and not any(r[1] in ("0149", "012F") for r in rq),
)
check("wanted echoed", fr[-1][1][4] == mask)
span = fr[-1][0] - fr[0][0]
check("at most ~10 frames a second", len(fr) / span < 12, f"{len(fr) / span:.1f}/s, {len(rq) / span:.1f} requests/s")
check("ended cleanly", rc == 0, rc)
fr, v, rq, rc, err, _ = run(["speed"], 5)
check(
    "dynamics page: only the speed is asked",
    {r[1][:4] for r in rq} == {"010D"} and set(v) == {"speed"},
    sorted({r[1] for r in rq}),
)
fr, v, rq, rc, err, _ = run([], 4)
check("nothing shown: nothing asked, MOST not even opened", not rq and "transport" not in err and len(fr) >= 3)
fr, v, rq, rc, err, _ = run(["coolant"], 6, fake="no-4300")
check(
    "coolant falls back to PID 05", abs(v.get("coolant", 0) - 111) < 0.01 and sum(r[1] == "224300" for r in rq) == 1, v
)
fr, v, rq, rc, err, _ = run(["pedal"], 6, fake="no-egs")
check(
    "pedal falls back to P49 when EGS refuses",
    abs(v.get("pedal", -1) - (73 - 36) * 100 / (255 - 36)) < 0.02 and sum(r[1] == "22DA2C" for r in rq) == 1,
    v,
)
fr, v, rq, rc, err, _ = run(["rpm", "speed"], 9, fake="refuse")
check("tunnel refusals: no values, few requests, still alive", not v and 2 <= len(rq) <= 12 and rc == 0, len(rq))
fr, v, rq, rc, err, _ = run(["rpm", "speed"], 10, fake="drop")
check("link lost: says so and ends with 1", rc == 1 and fr[-1][1][3] == 2 and fr[-1][1][5] == 0)
fr, v, rq, rc, err, _ = run(["volt"], 5, codes=1)
last = fr[-1][1]
check(
    "fault codes on request",
    last[61] == 2 and last[62] == 1 and sum(r[1].startswith("1902") for r in rq) == 1,
    last[61:65],
)
p = subprocess.run(
    [sys.argv[1], "--seconds", "4", "--signals", "0x7ffffff", "--print"],
    env=dict(os.environ, ID6_FAKE_MOST="up", ID6_FAKE_MOST_DELAY_MS="30"),
    capture_output=True,
    text=True,
)
check(
    "--print shows the readings",
    "oilT=108.00" in p.stdout and "transT=81.00" in p.stdout,
    p.stdout.strip().splitlines()[-1][:60],
)
a = subprocess.Popen(
    [sys.argv[1], "--seconds", "3"], env=dict(os.environ, ID6_FAKE_MOST="up"), stderr=subprocess.DEVNULL
)
time.sleep(0.4)
b = subprocess.run([sys.argv[1], "--seconds", "3"], stderr=subprocess.DEVNULL)
check("a second reader refuses", b.returncode == 1)
a.wait()
sys.exit(bool(problems))

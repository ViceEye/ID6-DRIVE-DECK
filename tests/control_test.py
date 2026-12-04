#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The control port as the entry plugin uses it: replies, the lease, one deck only. control_test.py <deck binary>"""
import socket, subprocess, sys, time

deck, P = sys.argv[1], 42999


def start():
    return subprocess.Popen(
        [
            deck,
            "run",
            "--sink",
            "null",
            "--ctl",
            str(P),
            "--port",
            "42998",
            "--worker",
            "42997",
            "--lease",
            "1",
            "--hidden",
        ],
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
    )


s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.connect(("127.0.0.1", P))
s.settimeout(1)


def ask(t):
    s.send(t.encode())
    try:
        return s.recv(64).decode()
    except OSError:
        return None


def check(name, got, want):
    print("ok  " if got == want else "FAIL", name, repr(got))
    bad.append(got != want)


bad, a = [], start()
for _ in range(50):
    time.sleep(0.1)
    if ask("show") == "show 0":
        break
check("push on a tab", ask("press"), "press 0")
check("settings", ask("settings"), "settings 1")
check("settings again", ask("settings"), "settings 1")
check("pick list", ask("press"), "press 1")
check("pick list -> settings", ask("back"), "back 1")
check("settings -> top", ask("back"), "back 0")
for _ in range(6):
    s.send(b"right")
check("detail", ask("press"), "press 1")
check("shown again", ask("show"), "show 1")
check("detail -> top", ask("back"), "back 0")
check("hide", ask("hide"), "hide 0")
check("show", ask("show"), "show 0")
b = start()
out = b.communicate(timeout=20)[0]
check("a second deck refuses", b.returncode, 1)
time.sleep(1.6)
s.send(b"quit")
out = a.communicate(timeout=10)[0]
check("lease ran out and hid it", "no word from the entry plugin" in out, True)
sys.exit(any(bad))

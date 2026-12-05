#!/usr/bin/env python3
"""Puts family-control rules (kernel/famrules.c's file) on a test disk image.

  family-rules.py IMAGE [KEY=VALUE ...]

  pin=123456        the parents' PIN (as given; 123456 if not)
  on=0|1            the controls (1)
  day=MIN           the daily limit, every day (none)
  bed=H:MM-H:MM     bedtime, every day (none)
  games=MIN         the games together
  app=NAME,MODE,MIN an app: mode 0 allowed, 1 blocked, 2 always open; MIN -1 none (may repeat)
  locknow=1, bonus=SECONDS, fails=N, zone=N
  web=MODE,DNS      websites: 0 no limits, 1 block list, 2 only listed; DNS 1: block adult sites
  site=LIST,NAME    a site: list 0 blocked, 1 allowed (may repeat)
  link=1            the phone is registered with the server, one parent linked (tests/linux/family-server.py)
  link=2            registered, no parent linked
"""
import hashlib
import subprocess
import sys
import tempfile

ROUNDS = 20000


def pin_hash(salt, pin):
    h = hashlib.sha256(salt + pin.encode()).digest()
    for _ in range(ROUNDS - 1):
        h = hashlib.sha256(h + salt + pin.encode()).digest()
    return h


def minutes(clock):
    h, m = clock.split(":")
    return int(h) * 60 + int(m)


def main():
    image = sys.argv[1]
    opt = {"pin": "123456", "on": "1", "day": "-1", "games": "-1", "locknow": "0", "bonus": "0", "fails": "0",
           "zone": "-1"}
    apps, sites = [], []
    for arg in sys.argv[2:]:
        k, v = arg.split("=", 1)
        if k == "app":
            apps.append(v.split(","))
        elif k == "site":
            sites.append(v.split(","))
        else:
            opt[k] = v
    bed_on, start, end = 0, 21 * 60, 7 * 60
    if "bed" in opt:
        bed_on = 1
        start, end = (minutes(x) for x in opt["bed"].split("-"))
    salt = bytes(range(16))
    lines = ["family-rules 1", "seq 5", "on " + opt["on"], "pin %s %s" % (salt.hex(), pin_hash(salt, opt["pin"]).hex()),
             "fails " + opt["fails"], "zone " + opt["zone"], "games " + opt["games"], "locknow " + opt["locknow"],
             "bonus " + opt["bonus"]]
    lines += ["day %d %s %d %d %d" % (d, opt["day"], bed_on, start, end) for d in range(7)]
    lines += ["app %s %s %s" % (mode, limit, name) for name, mode, limit in apps]
    if "web" in opt:
        lines.append("web %s %s" % tuple(opt["web"].split(",")))
    lines += ["site %s %s" % (n, name) for n, name in sites]
    lines.append("end")
    disk = image + "@@8388608"
    for folder in ("::/LiteKern", "::/LiteKern/family"):
        subprocess.run(["mmd", "-D", "s", "-i", disk, folder], stdin=subprocess.DEVNULL, capture_output=True)
    with tempfile.NamedTemporaryFile("w", newline="\n", delete=False) as f:
        f.write("\n".join(lines) + "\n")
    subprocess.run(["mcopy", "-o", "-i", disk, f.name, "::/LiteKern/family/rules.a"], check=True,
                   stdin=subprocess.DEVNULL)
    if opt.get("link") in ("1", "2"):
        link = ["family-link 1", "seq 1", "device 11111111-2222-3333-4444-555555555555", "secret " + "ab" * 32,
                "last 0", "parent mum@test.invalid", "end"]
        if opt["link"] == "2":
            link.remove("parent mum@test.invalid")
        with tempfile.NamedTemporaryFile("w", newline="\n", delete=False) as f:
            f.write("\n".join(link) + "\n")
        subprocess.run(["mcopy", "-o", "-i", disk, f.name, "::/LiteKern/family/link.a"], check=True,
                       stdin=subprocess.DEVNULL)


main()

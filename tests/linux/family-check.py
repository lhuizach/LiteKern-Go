#!/usr/bin/env python3
"""Numbers for the family controls' tests in test-linux.sh (phase 1, kernel/family.c).

  family-check.py MODE < the shell's log

prints lines "famcheck: NAME ok" or "famcheck: NAME FAIL why" that the test then matches. The tests
run the shell with LKX_FAMILY_SPEED=N (a second of real time counts as N), so what's checked are
sizes, with room for the start-up and the animations, never exact seconds.

  gating   gating.img run: on 200x. About 8.5 real seconds with the screen on and the phone unlocked
           (1 home, 2.5 in Calculator, 3 home with Calculator running behind), then 5 locked and dark.
  reload   what the run after it loaded, against what the one before it saved last
"""
import re
import sys

SPEED = 200
SAVED = re.compile(r"^family: saved day (\d+): (\d+) s(.*)$")
APP = re.compile(r" \[(.+?) (\d+)\]")


def saved(log):
    out = []
    for line in log.splitlines():
        m = SAVED.match(line)
        if m:
            apps = {a: int(s) for a, s in APP.findall(m.group(3))}
            out.append((int(m.group(1)), int(m.group(2)), apps))
    return out


def report(name, ok, why=""):
    print("famcheck: %s %s" % (name, "ok" if ok else "FAIL " + why))


def main():
    mode = sys.argv[1]
    log = sys.stdin.read()
    rows = saved(log)
    if not rows:
        report(mode, False, "no saved line")
        return
    day, total, apps = rows[-1]
    calc = apps.get("Calculator", 0)
    if mode == "gating":
        report("calculator counted", 150 <= calc <= SPEED * 3.7, "Calculator %d s" % calc)
        report("background not counted", calc <= SPEED * 3.7, "Calculator %d s (it ran 3 s behind the home screen)" % calc)
        report("home counted in the total only", total >= calc + 500 and "Home" not in apps, "total %d, Calculator %d, %r" % (total, calc, apps))
        report("locked time not counted", total <= SPEED * 11.5, "total %d s (the dark 5 s alone is %d)" % (total, SPEED * 5))
        # the save when the screen went dark and the one after it came back differ by about what was on
        lock = [r for r in rows if r[1] <= total]
        report("saved when it stopped", len(lock) >= 2, "%d saves" % len(lock))
        print("famcheck: last %d %d %r" % (day, total, apps))
    elif mode == "reload":
        before = int(sys.argv[2])
        m = re.search(r"^family: loaded, day (\d+) so far (\d+) s$", log, re.M)
        if not m:
            report("reload", False, "no loaded line")
            return
        so_far = int(m.group(2))
        report("reload keeps the count", so_far >= before - SPEED * 0.6 and so_far <= before + 1, "loaded %d, saved %d" % (so_far, before))
        report("reload counts on", total > so_far, "total %d after %d" % (total, so_far))
    else:
        raise SystemExit("mode?")


main()

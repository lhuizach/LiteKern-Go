#!/usr/bin/env python3
# Go's product film: real screenshots of Go from the PC build, 720x1280, for the video to animate.
# In WSL, in a checkout that has been built (make -f platform/Makefile):
#   python3 tools/film/shoot.py OUTDIR [scene ...]
# A scene is an app's name (opened from the home screen) and what to do in it: "x,y" taps, "s:N" waits,
# "k:KEY" sends a key or any other headless step (tests/linux/appslot.py says where icons are).
import os, shutil, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SCENES = {
    "home":       (None, ""),
    "lock":       (None, "k:phone_power s:1.5 k:phone_power s:1"),
    "snake":      ("Snake", ""),
    "brickfit":   ("Brickfit", ""),
    "stackfall":  ("Stackfall", ""),
    "melonknife": ("Melon Knife", ""),
    "weather":    ("Weather", ""),
    "music":      ("Music", ""),
    "files":      ("Files", ""),
    "gallery":    ("Gallery", ""),
    "settings":   ("Settings", ""),
    "about":      ("Settings", "360,880 s:1"),
}


def shoot(name, out):
    app, seq = SCENES[name]
    disk = os.path.join(out, "disk.img")
    shutil.copy(os.path.join(ROOT, "build/litekernx.img"), disk)
    cur, steps = [360, 640], ["sleep:12"]           # past the boot animation

    def go(x, y):
        steps.append("move:%d,%d" % (x - cur[0], y - cur[1]))
        cur[:] = [x, y]

    def tap(x, y, wait):
        go(x, y)
        steps.append("sleep:0.2 press:1 release sleep:%s" % wait)

    if app:
        slot = subprocess.check_output([sys.executable, os.path.join(ROOT, "tests/linux/appslot.py"), app]).split()
        x, y, page = (int(v) for v in (slot + [b"0"])[:3])
        for _ in range(page):
            steps.append("move:240,0 sleep:0.2 press:1 sleep:0.1 move:-150,0 sleep:0.05 move:-150,0 sleep:0.05 "
                         "move:-150,0 sleep:0.1 release sleep:1.0 move:210,0")
        tap(x, y, 3)
    for t in seq.split():
        if t.startswith("s:"):
            steps.append("sleep:" + t[2:])
        elif t.startswith("k:"):
            steps.append(t[2:])
        else:
            tap(*(int(v) for v in t.split(",")), 0.7)
    png = os.path.join(out, name + ".png")
    steps.append("shot:" + png)
    subprocess.run(["timeout", "90", os.path.join(ROOT, "build-linux/lkx-shell"), "--backend", "headless", "--disk", disk,
                    "--size", "720x1280", "--keys", " ".join(steps), "--for", "45"], cwd=ROOT, capture_output=True)
    print(name, "ok" if os.path.exists(png) else "FAILED", flush=True)


if __name__ == "__main__":
    out = os.path.abspath(sys.argv[1])
    os.makedirs(out, exist_ok=True)
    for name in sys.argv[2:] or SCENES:
        shoot(name, out)
    os.remove(os.path.join(out, "disk.img"))

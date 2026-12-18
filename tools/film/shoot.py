#!/usr/bin/env python3
# Go's product film: real screens and real motion from the PC build, 720x1280, for tools/film/render.py.
# In WSL, in a checkout that has been built (make -f platform/Makefile), with mtools:
#   python3 tools/film/shoot.py OUTDIR [-j N] [scene ...]
# Each scene runs the headless shell on its own copy of the disk, with the demo things on it (pictures from
# tools/film/demo/pictures go in Pictures/Camera; songs from tools/film/demo/music are its music folder).
# Steps: "x,y" a tap, "s:N" wait, "k:KEY" a key, "d:X1,Y1,X2,Y2[,MS[,N]]" a drag, "h:X,Y,S" press and hold
# (still held after), "mv:X,Y,MS[,N]" move there with the button as it is, "r:release" let go,
# "p:NAME" a still (OUTDIR/scene-NAME.png), "b:NAME:N:S" N stills S seconds apart, "rec:NAME" starts
# recording every frame into OUTDIR/scene-NAME/ (raw .bgra named by the shell's clock), "stop" ends it,
# "ts:X" runs the shell's clock at X of real time (slow motion for recording; waits stretch with it),
# anything else is passed through as a headless step (platform/headless.c).
import os, shutil, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DEMO = os.path.join(ROOT, "tools/film/demo")
OFF = "@@8388608"                                   # the data partition in the disk image

# name: (app to open from the home screen or None, steps, extra environment)
SCENES = {
    "home":       (None, "p:still", {}),
    "lock":       (None, "k:phone_power s:1.5 k:phone_power s:1 p:still", {}),
    # the lock screen to the home screen: a swipe up, recorded
    "unlock":     (None, "k:phone_power s:1.5 k:phone_power s:1 ts:0.25 rec:swipe "
                         "d:360,1150,360,420,140,7 s:0.6 stop", {}),
    # the control centre follows the finger, then settles
    "cc":         (None, "ts:0.25 rec:pull d:360,10,360,900,500,20 s:0.5 stop p:open", {}),
    # home screen paging, both ways
    # home screen paging, to page 2 and back
    "paging":     (None, "ts:0.25 rec:page d:620,700,100,700,200,8 s:0.15 d:100,700,620,700,200,8 s:0.5 stop", {}),
    # an app opens: Melon Knife from the home screen, recorded
    "appopen":    (None, "ts:0.25 rec:open 444,976 s:0.5 stop", {}),
    # a folder: edit mode, drag Snake onto Brickfit and hold, then open it
    # (edit mode shows the grid smaller: Snake at 299,672 and Brickfit at 178,672 there; Done at 630,1196)
    "folder":     (None, "h:400,1100,1.5 r:release s:1 h:299,672,0.4 mv:178,672,300 s:1.0 r:release s:1 "
                         "630,1196 s:1.2 ts:0.25 rec:pop 108,792 s:0.6 stop p:open", {}),
    "edit":       (None, "h:400,1100,1.5 p:held r:release s:1 p:edit", {}),
    "snake":      ("Snake", "357,499 s:1 d:360,700,600,700,120,4 s:0.8 d:360,700,360,400,120,4 s:0.8 "
                            "d:360,700,120,700,120,4 s:0.5 b:play:6:0.15", {}),
    # blocks land about 110 px above the finger
    "brickfit":   ("Brickfit", " ".join("d:%d,1064,%d,%d,250 s:0.5" % (bx, x, y) for bx, x, y in (
        (125, 110, 1000), (352, 330, 1000), (587, 560, 1000), (125, 110, 920), (352, 330, 920), (587, 560, 920),
        (125, 650, 1000), (352, 650, 840), (587, 110, 840), (125, 330, 760), (352, 560, 760), (587, 450, 680),
        (125, 200, 680), (352, 600, 600), (587, 150, 600))) + " s:0.5 p:play", {}),
    "stackfall":  ("Stackfall", "360,675 s:1 " + " ".join(
        "d:360,600,%d,600,120,4 s:0.15 %sd:360,500,360,850,60,3 s:0.6" % (x, "360,700 s:0.15 " if k % 2 else "")
        for k, x in enumerate((140, 560, 240, 470, 120, 600, 330, 200))) + " s:0.3 b:play:6:0.2", {}),
    "melonknife": ("Melon Knife", "360,992 s:1.2 360,900 s:0.7 360,900 s:0.7 360,900 s:0.5 b:play:8:0.1", {}),
    "trafficracer": ("Traffic Racer", "p:menu", {}),
    "camera":     ("Camera", "s:2 p:photo 411,1003 s:1 357,1131 s:2.2 p:video 357,1131 s:1",
                   {"LKX_FAKE_CAMERA": os.path.join(DEMO, "cam.ppm")}),
    "gallery":    ("Gallery", "s:2 p:grid", {}),
    "music":      ("Music", "s:1.5 p:library 360,300 s:1.5 p:playing", {}),
    "r3lay":      ("R3lay", "s:2 p:still", {}),
    "settings":   ("Settings", "p:still", {}),
    "about":      ("Settings", "360,880 s:1 p:still", {}),
}


def to_png(d):
    """A recording's raw frames to PNGs named by the shell's clock (ms), if Pillow is there (WSL: unpack Ubuntu's
    python3-pil into ~/pil and set PYTHONPATH and LD_LIBRARY_PATH); else they stay raw."""
    try:
        from PIL import Image
    except ImportError:
        return
    for n in sorted(os.listdir(d)):
        if n.endswith(".bgra"):
            raw = os.path.join(d, n)
            Image.frombytes("RGB", (720, 1280), open(raw, "rb").read(), "raw", "BGRX").save(
                os.path.join(d, "%08d.png" % int(n[:-5])), compress_level=1)
            os.remove(raw)


def demo_disk(disk):
    shutil.copy(os.path.join(ROOT, "build/litekernx.img"), disk)
    pics = os.path.join(DEMO, "pictures")
    if os.path.isdir(pics):
        for d in ("::/Pictures", "::/Pictures/Camera"):         # -D s: no question if it's there
            subprocess.run(["mmd", "-D", "s", "-i", disk + OFF, d], capture_output=True, stdin=subprocess.DEVNULL)
        for n in sorted(os.listdir(pics)):
            subprocess.run(["mcopy", "-o", "-i", disk + OFF, os.path.join(pics, n), "::/Pictures/Camera/" + n],
                           check=True, stdin=subprocess.DEVNULL)


def shoot(name, out):
    app, seq, env = SCENES[name]
    disk = os.path.join(out, name + ".disk.img")
    demo_disk(disk)
    cur, steps = [360, 640], ["sleep:12", "nopointer", "gap:0.02"]     # past the boot animation

    def go(x, y):
        x, y = max(0, min(719, x)), max(0, min(1279, y))
        steps.append("move:%d,%d" % (x - cur[0], y - cur[1]))
        cur[:] = [x, y]

    def tap(x, y, wait):
        go(x, y)
        steps.append("sleep:0.1 press:1 sleep:0.08 release sleep:%s" % wait)

    if app:
        slot = subprocess.check_output([sys.executable, os.path.join(ROOT, "tests/linux/appslot.py"), app]).split()
        x, y, page = (int(v) for v in (slot + [b"0"])[:3])
        for _ in range(page):
            go(600, 700)
            steps.append("sleep:0.2 press:1 sleep:0.05")
            for _ in range(6):
                go(cur[0] - 80, 700)
                steps.append("sleep:0.03")
            steps.append("release sleep:1.0")
        tap(x, y, 3)
    for t in seq.split():
        if t.startswith("s:"):
            steps.append("sleep:" + t[2:])
        elif t.startswith("k:"):
            steps.append(t[2:])
        elif t.startswith("r:"):
            steps.append(t[2:])
        elif t.startswith("ts:"):
            steps.append("timescale:" + t[3:])
        elif t.startswith("p:"):
            steps.append("shot:%s/%s-%s.png" % (out, name, t[2:]))
        elif t.startswith("b:"):
            _, what, n, gap = t.split(":")
            for i in range(int(n)):
                steps.append("shot:%s/%s-%s%02d.png sleep:%s" % (out, name, what, i, gap))
        elif t.startswith("rec:"):
            d = os.path.join(out, "%s-%s" % (name, t[4:]))
            shutil.rmtree(d, ignore_errors=True)
            os.makedirs(d)
            steps.append("rec:" + d)
        elif t == "stop":
            steps.append("recstop")
        elif t.startswith("d:"):
            v = [int(a) for a in t[2:].split(",")]
            x1, y1, x2, y2 = v[:4]
            ms = v[4] if len(v) > 4 else 300
            n = v[5] if len(v) > 5 else 10
            go(x1, y1)
            steps.append("sleep:0.05 press:1")
            for i in range(1, n + 1):
                go(x1 + (x2 - x1) * i // n, y1 + (y2 - y1) * i // n)
                steps.append("sleep:%.3f" % (ms / 1000 / n))
            steps.append("release sleep:0.3")
        elif t.startswith("mv:"):                                  # move with the button as it is
            v = [int(a) for a in t[3:].split(",")]
            x1, y1, n = cur[0], cur[1], v[3] if len(v) > 3 else 8
            for i in range(1, n + 1):
                go(x1 + (v[0] - x1) * i // n, y1 + (v[1] - y1) * i // n)
                steps.append("sleep:%.3f" % (v[2] / 1000 / n))
        elif t.startswith("h:"):
            x, y, s = t[2:].split(",")
            go(int(x), int(y))
            steps.append("sleep:0.05 press:1 sleep:%s" % s)          # still held: "r:release" lets go
        else:
            tap(*(int(v) for v in t.split(",")), 0.7)
    steps.append("quit")
    e = dict(os.environ, LKX_FAKE_CLOCK="2026-12-18 10:08", **env)     # one time on every screen
    music = os.path.join(DEMO, "music")
    if os.path.isdir(music):
        e["LKX_MUSIC_DIR"] = music
    r = subprocess.run(["timeout", "240", os.path.join(ROOT, "build-linux/lkx-shell"), "--backend", "headless",
                        "--disk", disk, "--size", "720x1280", "--keys", " ".join(steps), "--for", "200"],
                       cwd=ROOT, capture_output=True, env=e, text=True, errors="replace")
    open(os.path.join(out, name + ".log"), "w").write(r.stdout + r.stderr)
    os.remove(disk)
    for t in seq.split():
        if t.startswith("rec:"):
            to_png(os.path.join(out, "%s-%s" % (name, t[4:])))
    made = [n for n in os.listdir(out) if n.startswith(name + "-")]
    print(name, ", ".join(sorted(made)) if made else "FAILED", flush=True)


if __name__ == "__main__":
    args, jobs = sys.argv[1:], 4
    if "-j" in args:
        i = args.index("-j")
        jobs = int(args[i + 1])
        del args[i:i + 2]
    out = os.path.abspath(args[0])
    os.makedirs(out, exist_ok=True)
    with ThreadPoolExecutor(jobs) as ex:
        list(ex.map(lambda n: shoot(n, out), args[1:] or SCENES))

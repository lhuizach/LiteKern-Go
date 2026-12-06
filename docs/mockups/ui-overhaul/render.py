#!/usr/bin/env python3
"""Draws the UI overhaul mockups (docs/UI-OVERHAUL-PLAN.md). In WSL, after
`make -f platform/Makefile` and `bash docs/mockups/ui-overhaul/shots.sh` + `shell-shots.sh`:

    python3 docs/mockups/ui-overhaul/render.py

Builds mock.c against the phone's own gfx, text and theme objects; writes the screens in new/ and
the sheets next to it. The icons and the app switcher's thumbnails are cut from today/'s screenshots."""
import os, subprocess, sys, tempfile
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools"))
sys.path.insert(0, HERE)
from lkx_png import read_rgba
from sheet import write_png  # noqa

W, H = 720, 1280

def to_rgb(src, dst):
    w, h, rows = read_rgba(src)
    with open(dst, "wb") as f:
        f.write(bytes(c for row in rows for p in row for c in p[:3]))

def portrait(src, dst):
    w, h, rows = read_rgba(src)
    scale = max(W / w, H / h)
    x0, y0 = (w - W / scale) / 2, (h - H / scale) / 2
    xs = [min(w - 1, int(x0 + i / scale)) for i in range(W)]
    out = bytearray()
    for j in range(H):
        row = rows[min(h - 1, int(y0 + j / scale))]
        for i in xs:
            out += bytes(row[i][:3])
    open(dst, "wb").write(out)

def main():
    today = os.path.join(HERE, "today-raw")
    new = os.path.join(HERE, "new")
    os.makedirs(new, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        for n in ("veil", "lumen", "halo", "ember", "aurora", "dusk"):
            portrait(os.path.join(ROOT, "assets", "wallpapers", n + ".png"), os.path.join(tmp, n + ".rgb"))
        for n in ("shell-home", "shell-lock", "calculator", "settings", "files"):
            to_rgb(os.path.join(today, n + ".png"), os.path.join(tmp, n + ".rgb"))
        bar = os.path.join(tmp, "bar.rgb")
        _, _, rows = read_rgba(os.path.join(today, "calculator.png"))
        open(bar, "wb").write(bytes(c for row in rows[:56] for p in row for c in p[:3]))
        objs = ["build-linux/kernel/%s.o" % n for n in ("gfx", "text", "theme", "font")] + ["build-linux/gen/uifont.o", "build-linux/gen/vgafont.o"]
        exe = os.path.join(tmp, "mock")
        subprocess.run(["gcc", "-std=gnu11", "-O2", "-Wall", "-Wextra", "-Wno-missing-field-initializers", "-Wno-unused-function",
                        "-DLKX_LINUX", "-Iplatform/include", "-I.", "-Ibuild/gen", "-o", exe, os.path.join(HERE, "mock.c")] + objs,
                       cwd=ROOT, check=True)
        subprocess.run([exe, tmp, tmp, bar], check=True)
        names = []
        for name in sorted(os.listdir(tmp)):
            if name.endswith(".ppm"):
                raw = open(os.path.join(tmp, name), "rb").read().split(b"\n", 3)[3]
                write_png(os.path.join(new, name[:-4] + ".png"), W, H, raw)
                names.append(name[:-4])
        print(len(names), "screens in", new)

if __name__ == "__main__":
    main()

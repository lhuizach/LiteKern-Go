#!/usr/bin/env python3
"""Draws the Settings mockups (docs/SETTINGS-PLAN.md). In WSL, after
`make -f platform/Makefile`:   python3 docs/mockups/settings/render.py

Builds mock.c against the phone's own gfx, text and theme objects, and writes the screens and two
side-by-side sheets next to this file. The status bar is a plain black strip with a clock."""
import os
import struct
import subprocess
import sys
import tempfile
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools"))
from lkx_png import read_rgba  # noqa: E402

W, H = 720, 1280


def write_png(path, w, h, rgb):
    raw = b"".join(b"\0" + rgb[y * w * 3:(y + 1) * w * 3] for y in range(h))

    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def portrait(src, dst):
    """The middle of a wallpaper, filling 720x1280 (nearest pixel: they're only thumbnails)."""
    w, h, rows = read_rgba(src)
    scale = max(W / w, H / h)
    x0, y0 = (w - W / scale) / 2, (h - H / scale) / 2
    out = bytearray()
    xs = [min(w - 1, int(x0 + i / scale)) for i in range(W)]
    for j in range(H):
        row = rows[min(h - 1, int(y0 + j / scale))]
        for i in xs:
            out += bytes(row[i][:3])
    with open(dst, "wb") as f:
        f.write(out)


def sheet(path, screens, columns):
    """Screens at half size, side by side."""
    sw, sh, gap = W // 2, H // 2, 20
    nrows = (len(screens) + columns - 1) // columns
    tw, th = columns * sw + (columns + 1) * gap, nrows * sh + (nrows + 1) * gap
    out = bytearray(b"\x80" * (tw * th * 3))
    for k, rgb in enumerate(screens):
        ox, oy = gap + k % columns * (sw + gap), gap + k // columns * (sh + gap)
        for y in range(sh):
            line = bytearray()
            for x in range(sw):
                p = [(y * 2 + dy) * W * 3 + (x * 2 + dx) * 3 for dy in (0, 1) for dx in (0, 1)]
                line += bytes((rgb[p[0] + c] + rgb[p[1] + c] + rgb[p[2] + c] + rgb[p[3] + c]) // 4 for c in range(3))
            at = ((oy + y) * tw + ox) * 3
            out[at:at + sw * 3] = line
    write_png(path, tw, th, bytes(out))


def main():
    with tempfile.TemporaryDirectory() as tmp:
        for n in ("veil", "lumen", "halo", "ember", "aurora", "dusk"):
            portrait(os.path.join(ROOT, "assets", "wallpapers", n + ".png"), os.path.join(tmp, n + ".rgb"))
        objs = ["build-linux/kernel/%s.o" % n for n in ("gfx", "text", "theme", "font")] + ["build-linux/gen/uifont.o", "build-linux/gen/vgafont.o"]
        exe = os.path.join(tmp, "mock")
        subprocess.run(["gcc", "-std=gnu11", "-O2", "-Wall", "-Wextra", "-Wno-missing-field-initializers", "-DLKX_LINUX", "-Iplatform/include", "-I.",
                        "-Ibuild/gen", "-o", exe, os.path.join(HERE, "mock.c")] + objs, cwd=ROOT, check=True)
        # The status bar: the top of a real headless screenshot, if one is given.
        bar = os.path.join(tmp, "bar.rgb")
        shot = sys.argv[1] if len(sys.argv) > 1 else None
        with open(bar, "wb") as f:
            if shot:
                _, _, rows = read_rgba(shot)
                f.write(bytes(c for row in rows[:56] for p in row for c in p[:3]))
            else:
                f.write(bytes(W * 56 * 3))
        subprocess.run([exe, tmp, tmp, bar], check=True)
        screens = {}
        for name in sorted(os.listdir(tmp)):
            if name.endswith(".ppm"):
                with open(os.path.join(tmp, name), "rb") as f:
                    screens[name[:-4]] = f.read().split(b"\n", 3)[3]
                write_png(os.path.join(HERE, name[:-4] + ".png"), W, H, screens[name[:-4]])
        pick = lambda *n: [screens[x] for x in n]
        sheet(os.path.join(HERE, "sheet-1.png"), pick("01-home", "02-wifi", "03-wifi-sheet", "04-display",
                                                      "05-auto-lock", "06-wallpaper"), 3)
        sheet(os.path.join(HERE, "sheet-2.png"), pick("07-lock-screen", "08-clock-style", "09-battery",
                                                      "10-date-time", "11-about", "13-display-light"), 3)
        print("%d screens and 2 sheets in %s" % (len(screens), HERE))


if __name__ == "__main__":
    main()

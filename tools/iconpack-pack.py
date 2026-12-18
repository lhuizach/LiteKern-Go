#!/usr/bin/env python3
"""An icon pack's PNGs (not its sheet.png or wallpaper.png) (assets/icon-packs/<name>/<icon>.png, 112x112) -> one .lkxi file (kernel/iconpack.c):
"LKXI" u32 1, u32 count, u32 112; count x (name[24], u32 offset, u32 len); each icon 0xAARRGGBB words, raw deflate.
Usage: python3 tools/iconpack-pack.py assets/icon-packs/aero OUT.lkxi"""
import os, struct, sys, zlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lkx_png import read_rgba  # noqa: E402

src, out = sys.argv[1], sys.argv[2]
names = sorted(n[:-4] for n in os.listdir(src) if n.endswith(".png") and n not in ("sheet.png", "wallpaper.png"))
blobs = []
for n in names:
    w, h, px = read_rgba(os.path.join(src, n + ".png"))
    if (w, h) != (112, 112) or len(n) > 23:
        sys.exit("iconpack-pack: %s/%s.png must be 112x112 with a name under 24 letters" % (src, n))
    raw = b"".join(struct.pack("<I", (a << 24) | (r << 16) | (g << 8) | b) for row in px for (r, g, b, a) in row)
    c = zlib.compressobj(9, zlib.DEFLATED, -15)
    blobs.append(c.compress(raw) + c.flush())
head = 16 + 32 * len(names)
table, off = b"", head
for n, b in zip(names, blobs):
    table += n.encode().ljust(24, b"\0") + struct.pack("<II", off, len(b))
    off += len(b)
os.makedirs(os.path.dirname(out) or ".", exist_ok=True)
with open(out, "wb") as f:
    f.write(b"LKXI" + struct.pack("<III", 1, len(names), 112) + table + b"".join(blobs))
print("iconpack-pack: %d icons, %d bytes -> %s" % (len(names), off, out))

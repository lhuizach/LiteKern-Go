#!/usr/bin/env python3
"""sheet.py OUT.png IN.png... : screenshots at half size, 4 across, side by side."""
import os, struct, sys, zlib
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "tools"))
from lkx_png import read_rgba


def write_png(path, w, h, rgb):
    raw = b"".join(b"\0" + rgb[y * w * 3:(y + 1) * w * 3] for y in range(h))

    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    open(path, "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                           + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def sheet(out, files, cols=4):
    cols = min(cols, len(files))
    sw, sh, gap = 360, 640, 16
    nr = (len(files) + cols - 1) // cols
    tw, th = cols * sw + (cols + 1) * gap, nr * sh + (nr + 1) * gap
    buf = bytearray(b"\x70" * (tw * th * 3))
    for k, f in enumerate(files):
        w, h, rows = read_rgba(f)
        ox, oy = gap + k % cols * (sw + gap), gap + k // cols * (sh + gap)
        for y in range(sh):
            r0, r1 = rows[min(h - 1, 2 * y)], rows[min(h - 1, 2 * y + 1)]
            line = bytearray()
            for x in range(sw):
                a, b, c, d = r0[2 * x], r0[2 * x + 1], r1[2 * x], r1[2 * x + 1]
                for ch in range(3):
                    line.append((a[ch] + b[ch] + c[ch] + d[ch]) // 4)
            at = ((oy + y) * tw + ox) * 3
            buf[at:at + sw * 3] = line
    write_png(out, tw, th, bytes(buf))


if __name__ == "__main__":
    sheet(sys.argv[1], sys.argv[2:])

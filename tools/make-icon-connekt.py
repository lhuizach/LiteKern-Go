"""LiteConnekt's icon: two linked rings (a chain) in white and green over a dark blue rounded tile, drawn at
4x and scaled down. Plain Python (no Pillow). Usage: python3 tools/make-icon-connekt.py
Writes assets/icons/connekt.png (112)."""
import math, struct, zlib

N, K = 112, 4
S = N * K

def rrect(x, y, cx, cy, hw, hh, r):          # signed distance to a rounded rectangle
    qx, qy = abs(x - cx) - (hw - r), abs(y - cy) - (hh - r)
    return math.hypot(max(qx, 0), max(qy, 0)) + min(max(qx, qy), 0) - r

def ring(x, y, cx, cy, hw, hh, r, w):         # a rounded-rectangle outline, w thick
    return abs(rrect(x, y, cx, cy, hw, hh, r)) - w / 2

def over(dst, col, a):
    inv = 1 - a
    return tuple(dst[i] * inv + col[i] * a for i in range(3)) + (dst[3] * inv + 255 * a,)

rows = []
for py in range(N):
    row = bytearray()
    for px in range(N):
        acc = [0.0, 0.0, 0.0, 0.0]
        for sy in range(K):
            for sx in range(K):
                x, y = (px * K + sx + .5) / K * (1024 / N), (py * K + sy + .5) / K * (1024 / N)
                c = (0.0, 0.0, 0.0, 0.0)
                if rrect(x, y, 512, 512, 416, 416, 200) < 0:
                    c = (24, 52, 96, 255.0)
                    # left ring (white), right ring (green); the right one passes over the left at the top
                    # and under it at the bottom, like links of a chain
                    l = ring(x, y, 392, 512, 190, 130, 110, 56)
                    r = ring(x, y, 632, 512, 190, 130, 110, 56)
                    if l < 0 and not (r < 0 and y < 512):
                        c = over(c, (240, 244, 250), 1)
                    if r < 0:
                        c = over(c, (46, 194, 126), 1) if not (l < 0 and y >= 512) else c
                for i in range(4):
                    acc[i] += c[i]
        n = K * K
        a = acc[3] / n
        row += bytes([int(acc[0] / n * 255 / max(a, 1) + .5) if a else 0,
                      int(acc[1] / n * 255 / max(a, 1) + .5) if a else 0,
                      int(acc[2] / n * 255 / max(a, 1) + .5) if a else 0, int(a + .5)])
    rows.append(b"\0" + bytes(row))

def chunk(t, d):
    return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)

png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", N, N, 8, 6, 0, 0, 0)) + \
      chunk(b"IDAT", zlib.compress(b"".join(rows), 9)) + chunk(b"IEND", b"")
open("assets/icons/connekt.png", "wb").write(png)
print("assets/icons/connekt.png", len(png), "bytes")

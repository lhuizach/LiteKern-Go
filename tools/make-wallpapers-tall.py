#!/usr/bin/env python3
"""LiteKern Go - aurora, crossing, drift and dusk, drawn 720x1280 portrait for the phone.

    python3 tools/make-wallpapers-tall.py [OUT_DIR]     # default: assets/wallpapers

These four began as LiteKern X's 1024x600 pictures (tools/make-wallpaper.py and
tools/make-wallpapers-more.py), which the phone showed as a band across its middle.
These are the same designs laid out again for a tall screen: the same colours, drawn
from maths (no source images, so they're ours to ship), calm at the top for the clock
and the icons, with the colour and detail low down. Each has a light version.

Only the standard library is needed (a run takes a minute or two).
"""
import math
import os
import struct
import sys
import zlib

W, H = 720, 1280
HERE = os.path.dirname(os.path.abspath(__file__))
TAU = 2 * math.pi


def rgb(hex_):
    return tuple(int(hex_[i:i + 2], 16) / 255 for i in (1, 3, 5))


def smoothstep(e0, e1, x):
    t = (x - e0) / (e1 - e0)
    t = 0.0 if t < 0 else 1.0 if t > 1 else t
    return t * t * (3 - 2 * t)


def mix(a, b, t):
    return (a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t)


def screen(c, light, amount):
    """Light added: brightens without ever clipping to flat white."""
    if amount <= 0:
        return c
    return tuple(1 - (1 - c[i]) * (1 - min(1.0, light[i] * amount)) for i in range(3))


def glow(x, y, cx, cy, rx, ry):
    return math.exp(-(((x - cx) / rx) ** 2 + ((y - cy) / ry) ** 2))


def scaled(c, k):
    return (c[0] * k, c[1] * k, c[2] * k)


# Each picture: given light or not, returns a function of x that prepares a column and
# gives back a function of y. (Wave lines depend on x alone: worked out once.)

def aurora(light):
    if light:
        top, bottom = rgb("#f6f5f4"), rgb("#dceee8")
        curtain_a, curtain_b, land = rgb("#57e389"), rgb("#62a0ea"), rgb("#9fb3c8")
    else:
        top, bottom = rgb("#1b2030"), rgb("#14222a")
        curtain_a, curtain_b, land = rgb("#2ec27e"), rgb("#1c71d8"), rgb("#0e141c")

    def column(x):
        centre = 940 + 44 * math.sin(x / W * TAU * 0.9 + 0.4) + 28 * math.sin(x / W * TAU * 2.2)
        rays = 0.75 + 0.25 * math.sin(x / 9.0 + 2 * math.sin(x / 61.0))
        fade = smoothstep(-90, 150, x) * (1 - smoothstep(630, 800, x))
        colour = mix(curtain_a, curtain_b, min(1.0, max(0.0, (x - 120) / 480)))
        edge = 1030 + 16 * math.sin(x / W * TAU * 1.3 + 1.1) + 9 * math.sin(x / W * TAU * 3.2)

        def at(y):
            c = mix(top, bottom, y / (H - 1))
            d = y - centre
            # tall above its lower edge, gone soon below it
            a = math.exp(-(d / (190 if d < 0 else 80)) ** 2) * (1 - smoothstep(16, 64, d)) * rays * fade
            c = mix(c, colour, a * 0.35) if light else screen(c, colour, a * 0.55)
            return mix(c, land, smoothstep(-1.5, 1.5, y - edge) * 0.95)
        return at
    return column


def dusk(light):
    if light:
        top, horizon = rgb("#f6f5f4"), rgb("#f2d9e6")
        hills = [rgb("#c3b4e0"), rgb("#a8b6e8"), rgb("#8fa3d9")]
        sun = rgb("#f6c3a8")
    else:
        top, horizon = rgb("#202634"), rgb("#3d2a52")
        hills = [rgb("#3b2766"), rgb("#2a3a7a"), rgb("#1d2b5e")]
        sun = rgb("#c061cb")

    def column(x):
        edges = [base + 40 * math.sin(x / W * TAU * (0.65 + 0.25 * i) + 1.3 * i)
                 + 18 * math.sin(x / W * TAU * (1.6 + 0.35 * i) + 0.7 + i)
                 for i, base in enumerate((930, 1030, 1130))]

        def at(y):
            c = mix(top, horizon, (y / (H - 1)) ** 2.2)
            c = mix(c, sun, glow(x, y, 210, 990, 430, 280) * (0.35 if light else 0.25))
            for edge, hill in zip(edges, hills):
                inside = smoothstep(-1.5, 1.5, y - edge)
                if inside > 0:
                    shade = scaled(hill, 1.0 - 0.18 * min(1.0, max(0.0, (y - edge) / 200)))
                    c = mix(c, shade, inside * (0.85 if light else 0.92))
                rim = math.exp(-((y - edge) / 2.0) ** 2) * (0.10 if light else 0.18)
                if rim > 0.002:
                    c = mix(c, (1.0, 1.0, 1.0), rim) if light else screen(c, scaled(hill, 1.5), rim)
            return c
        return at
    return column


def drift(light):
    if light:
        top, bottom = rgb("#f6f5f4"), rgb("#e6e9f2")
        shapes = [rgb("#99c1f1"), rgb("#dc8add"), rgb("#93ddc2"), rgb("#62a0ea")]
    else:
        top, bottom = rgb("#202634"), rgb("#1a1f2c")
        shapes = [rgb("#1a5fb4"), rgb("#813d9c"), rgb("#26a269"), rgb("#1c71d8")]
    # soft discs, biggest first, gathered in the lower right: x, y, radius, colour, strength
    discs = ((650, 1150, 430, shapes[0], 0.55), (330, 1240, 320, shapes[1], 0.45),
             (760, 850, 230, shapes[2], 0.40), (540, 1080, 170, shapes[3], 0.50))

    def column(x):
        def at(y):
            c = mix(top, bottom, y / (H - 1))
            for cx, cy, r, colour, a in discs:
                disc = 1 - smoothstep(r - 55, r + 55, math.hypot(x - cx, y - cy))
                if disc > 0:
                    c = mix(c, colour, disc * a * 0.6) if light else screen(c, colour, disc * a)
            # calm above: the discs fade out as they climb
            return mix(c, mix(top, bottom, y / (H - 1)), (1 - smoothstep(560, 1000, y)) * 0.6)
        return at
    return column


def crossing(light):
    if light:
        top, bottom = rgb("#f6f5f4"), rgb("#dfe6f2")
        wave1, wave2 = rgb("#99c1f1"), rgb("#c3b4e0")
        glow_a, glow_b = rgb("#62a0ea"), rgb("#c061cb")
        x_a, x_b, gap_colour = rgb("#3584e4"), rgb("#9141ac"), rgb("#e4e9f2")
    else:
        top, bottom = rgb("#202634"), rgb("#1b2030")
        wave1, wave2 = rgb("#1a5fb4"), rgb("#613583")
        glow_a, glow_b = rgb("#1c71d8"), rgb("#9141ac")
        x_a, x_b, gap_colour = rgb("#48A6E8"), rgb("#C8D0DC"), rgb("#1b2030")
    cx, cy = 535, 985                   # where the two ribbons of the X cross
    k45 = math.sqrt(0.5)

    def column(x):
        waves = []
        for base, amp, freq, phase, colour, alpha in ((1075, 46, 1.0, 0.6, wave2, 0.55 if light else 0.70),
                                                      (1160, 36, 0.75, 2.4, wave1, 0.55 if light else 0.75)):
            waves.append((base + amp * math.sin(x / W * TAU * freq + phase), colour, alpha))

        def at(y):
            c = mix(top, bottom, y / (H - 1))
            k = 0.30 if light else 0.55
            c = screen(c, glow_b, glow(x, y, 40, 1330, 420, 340) * k)
            c = screen(c, glow_a, glow(x, y, 700, 1270, 380, 360) * k)
            for edge, colour, alpha in waves:
                inside = smoothstep(-1.5, 1.5, y - edge)
                if inside > 0:
                    depth = min(1.0, max(0.0, (y - edge) / 160))
                    c = mix(c, scaled(colour, 1.0 - 0.25 * depth), inside * alpha)
                rim = math.exp(-((y - edge) / 2.4) ** 2) * 0.25
                if rim > 0.002:
                    c = screen(c, scaled(colour, 1.6), rim)
            # the X: two soft ribbons, the sky one on top with a thin dark gap
            rx, ry = x - cx, y - cy
            d2 = rx * rx + ry * ry
            if d2 > 520 * 520:
                return c
            along_a, across_a = (rx + ry) * k45, (ry - rx) * k45     # the +45 degree ribbon
            along_b, across_b = (rx - ry) * k45, (rx + ry) * k45     # the -45 degree one
            ra = math.exp(-(across_a / 34) ** 2) * math.exp(-(along_a / 190) ** 4)
            rb = math.exp(-(across_b / 34) ** 2) * math.exp(-(along_b / 190) ** 4)
            gap = math.exp(-((abs(across_a) - 42) / 7) ** 2) * math.exp(-d2 / 85 ** 2)
            halo = math.exp(-d2 / 240 ** 2)
            if light:                   # a glow can't brighten a light sky: paint them
                c = mix(c, x_b, rb * 0.45)
                c = mix(c, gap_colour, gap * 0.7)
                c = mix(c, x_a, ra * 0.55)
                return mix(c, glow_a, halo * 0.06)
            c = screen(c, scaled(x_b, 0.8), rb * 0.8)
            c = mix(c, gap_colour, gap * 0.55)
            c = screen(c, x_a, ra * 0.9)
            return screen(c, x_a, halo * 0.18)
        return at
    return column


# An 8x8 ordered dither, so slow gradients don't break into stripes.
BAYER = ((0, 32, 8, 40, 2, 34, 10, 42), (48, 16, 56, 24, 50, 18, 58, 26), (12, 44, 4, 36, 14, 46, 6, 38),
         (60, 28, 52, 20, 62, 30, 54, 22), (3, 35, 11, 43, 1, 33, 9, 41), (51, 19, 59, 27, 49, 17, 57, 25),
         (15, 47, 7, 39, 13, 45, 5, 37), (63, 31, 55, 23, 61, 29, 53, 21))


def render(picture):
    """The picture's rows, RGB bytes."""
    rows = [bytearray(W * 3) for _ in range(H)]
    for x in range(W):
        at = picture(x)
        for y in range(H):
            c = at(y)
            t = BAYER[y & 7][x & 7] / 64.0
            for i in range(3):
                v = int(c[i] * 255 + t)
                rows[y][x * 3 + i] = 0 if v < 0 else 255 if v > 255 else v
    return rows


def write_png(path, rows):
    """8-bit RGB; each row gets whichever of PNG's Sub or Up filter suits it better."""
    prev = bytes(W * 3)
    raw = bytearray()
    for row in rows:
        sub = bytes((row[i] - (row[i - 3] if i >= 3 else 0)) & 255 for i in range(W * 3))
        up = bytes((row[i] - prev[i]) & 255 for i in range(W * 3))
        score = lambda d: sum(b if b < 128 else 256 - b for b in d)
        kind, data = (1, sub) if score(sub) < score(up) else (2, up)
        raw.append(kind)
        raw += data
        prev = row

    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(bytes(raw), 9)) + chunk(b"IEND", b""))


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, "..", "assets", "wallpapers")
    os.makedirs(out, exist_ok=True)
    for draw in (aurora, crossing, drift, dusk):
        for light in (False, True):
            name = draw.__name__ + ("-light" if light else "")
            rows = render(draw(light))
            path = os.path.join(out, name + ".png")
            write_png(path, rows)
            # How bright it is where the home screen's icons and names sit.
            luma = [(0.2126 * r[x] + 0.7152 * r[x + 1] + 0.0722 * r[x + 2]) / 255
                    for r in rows[56:800:4] for x in range(0, W * 3, 12)]
            print("%-15s %3d KB, icon area brightness: mean %.0f%%, %s %.0f%%"
                  % (name, os.path.getsize(path) // 1024, 100 * sum(luma) / len(luma),
                     "min" if light else "max", 100 * (min(luma) if light else max(luma))))


if __name__ == "__main__":
    main()

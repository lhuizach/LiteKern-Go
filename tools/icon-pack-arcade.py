"""Arcade icon pack: chunky neon pixel art on a 28x28 grid, scaled 4x so it stays crisp at 112 px. Dark CRT tiles
with a one-pixel neon border, each icon in its own neon colour with white highlight pixels.
Usage: python tools/icon-pack-arcade.py   (writes assets/icon-packs/arcade/)"""
import math, os, sys
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import iconpack_lib as L

ROOT = os.path.dirname(HERE)
N = 28
BG = (18, 14, 38)
BG2 = (28, 22, 58)
PINK, CYAN, LIME, YEL, ORG, VIO, RED, WHT = ((255, 60, 170), (40, 235, 255), (120, 255, 80), (255, 230, 60),
                                             (255, 140, 40), (170, 110, 255), (255, 70, 70), (255, 255, 255))


class Px:
    def __init__(self, neon):
        self.im = Image.new("RGBA", (N, N), (0, 0, 0, 0))
        self.neon = neon
        # the tile: rows 2..25, corners cut, a gradient of two darks, a neon border
        for y in range(2, 26):
            for x in range(2, 26):
                if (x in (2, 25) and y in (2, 3, 24, 25)) or (x in (3, 24) and y in (2, 25)):
                    continue
                self.im.putpixel((x, y), BG + (255,) if y < 14 else BG2 + (255,))
        for i in range(4, 24):
            for pt in ((i, 2), (i, 25), (2, i), (25, i)):
                self.put(*pt, tuple(int(c * 0.75) for c in neon))
        for pt in ((3, 3), (24, 3), (3, 24), (24, 24)):
            self.put(*pt, tuple(int(c * 0.75) for c in neon))
        for pt in ((5, 5), (22, 6), (7, 21), (21, 21)):         # a few stars
            self.put(*pt, (70, 60, 130))

    def put(self, x, y, c=None):
        if 0 <= x < N and 0 <= y < N:
            self.im.putpixel((x, y), (c or self.neon) + (255,))

    def rect(self, x0, y0, x1, y1, c=None, fill=False):
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                if fill or x in (x0, x1) or y in (y0, y1):
                    self.put(x, y, c)

    def line(self, x0, y0, x1, y1, c=None):
        dx, dy = abs(x1 - x0), -abs(y1 - y0)
        sx, sy = (1 if x0 < x1 else -1), (1 if y0 < y1 else -1)
        e = dx + dy
        while True:
            self.put(x0, y0, c)
            if x0 == x1 and y0 == y1:
                break
            e2 = 2 * e
            if e2 >= dy:
                e += dy
                x0 += sx
            if e2 <= dx:
                e += dx
                y0 += sy

    def circle(self, cx, cy, r, c=None, fill=False):
        for y in range(cy - r - 1, cy + r + 2):
            for x in range(cx - r - 1, cx + r + 2):
                d = math.hypot(x - cx, y - cy)
                if (fill and d <= r + 0.3) or (not fill and r - 0.7 <= d <= r + 0.3):
                    self.put(x, y, c)

    def out(self):
        return self.im.resize((112, 112), Image.NEAREST)


def icon(neon):
    return Px(neon)


def files():            # a cartridge
    p = icon(CYAN)
    p.rect(8, 7, 19, 20, fill=True)
    p.rect(10, 9, 17, 13, BG, fill=True)
    p.rect(11, 15, 16, 16, WHT, fill=True)
    p.rect(9, 18, 18, 20, (30, 170, 190), fill=True)
    p.put(8, 7, WHT); p.put(9, 7, WHT); p.put(10, 7, WHT)
    return p


def log():              # a terminal prompt
    p = icon(LIME)
    p.rect(6, 7, 21, 20)
    p.line(9, 10, 12, 13); p.line(12, 13, 9, 16)
    p.rect(14, 16, 18, 16, WHT, fill=True)
    return p


def settings():         # a cog
    p = icon(VIO)
    p.circle(13, 13, 5, fill=True)
    p.circle(13, 13, 2, BG, fill=True)
    for dx, dy in ((0, -8), (0, 8), (-8, 0), (8, 0), (-6, -6), (6, -6), (-6, 6), (6, 6)):
        p.rect(13 + dx - 1, 13 + dy - 1, 13 + dx + 1, 13 + dy + 1, fill=True)
    p.put(11, 11, WHT)
    return p


def calculator():
    p = icon(ORG)
    p.rect(7, 5, 19, 22)
    p.rect(9, 7, 17, 9, YEL, fill=True)
    for r in range(3):
        for k in range(3):
            p.rect(9 + k * 3, 12 + r * 3, 10 + k * 3, 13 + r * 3, fill=True)
    return p


def blocksmith():       # three blocks
    p = icon(LIME)
    p.rect(6, 6, 12, 12, fill=True)
    p.rect(15, 6, 21, 12, CYAN, fill=True)
    p.rect(10, 15, 16, 21, PINK, fill=True)
    p.put(7, 7, WHT); p.put(16, 7, WHT); p.put(11, 16, WHT)
    return p


def clock():
    p = icon(CYAN)
    p.circle(13, 13, 8)
    p.line(13, 13, 13, 8, WHT)
    p.line(13, 13, 17, 15, WHT)
    p.put(13, 13, YEL)
    return p


def globe():
    p = icon(CYAN)
    p.circle(13, 13, 8)
    p.rect(6, 13, 20, 13, fill=True)
    p.circle(13, 13, 4)
    p.line(13, 5, 13, 21)
    return p


def gallery():
    p = icon(PINK)
    p.rect(5, 7, 22, 20)
    p.line(6, 19, 11, 13); p.line(11, 13, 14, 16); p.line(14, 16, 17, 12); p.line(17, 12, 21, 18)
    p.circle(18, 10, 1, YEL, fill=True)
    return p


def taskmgr():          # a heartbeat on a screen
    p = icon(LIME)
    p.rect(4, 6, 23, 21)
    pts = [(6, 14), (10, 14), (12, 9), (14, 19), (16, 14), (21, 14)]
    for a, b in zip(pts, pts[1:]):
        p.line(*a, *b, WHT)
    return p


def r3lay():            # three linked nodes
    p = icon(VIO)
    pts = [(13, 6), (7, 18), (20, 18)]
    for a, b in ((0, 1), (1, 2), (2, 0)):
        p.line(*pts[a], *pts[b])
    for x, y in pts:
        p.circle(x, y, 3, WHT, fill=True)
    return p


def camera():
    p = icon(PINK)
    p.rect(5, 9, 22, 20)
    p.rect(10, 7, 16, 8, fill=True)
    p.circle(13, 14, 4, WHT)
    p.circle(13, 14, 1, YEL, fill=True)
    p.put(20, 11, YEL)
    return p


def music():
    p = icon(PINK)
    p.line(10, 18, 10, 7); p.line(11, 7, 11, 18)
    p.line(10, 7, 19, 5); p.line(10, 8, 19, 6)
    p.line(19, 6, 19, 16)
    p.circle(8, 19, 2, WHT, fill=True)
    p.circle(17, 17, 2, WHT, fill=True)
    return p


def brickfit():         # a grid of coloured blocks, one gap
    p = icon(YEL)
    cols = (RED, ORG, YEL, LIME, CYAN, VIO)
    k = 0
    for r in range(3):
        for c in range(3):
            if (r, c) == (2, 2):
                continue
            p.rect(6 + c * 6, 6 + r * 6, 10 + c * 6, 10 + r * 6, cols[k % 6], fill=True)
            k += 1
    return p


def snake():
    p = icon(LIME)
    pts = [(7, 20), (7, 8), (13, 8), (13, 18), (19, 18), (19, 10)]
    for a, b in zip(pts, pts[1:]):
        p.rect(min(a[0], b[0]) - 1, min(a[1], b[1]) - 1, max(a[0], b[0]) + 1, max(a[1], b[1]) + 1, fill=True)
    p.rect(18, 8, 20, 10, WHT, fill=True)
    p.put(22, 6, RED); p.put(21, 6, RED); p.put(22, 7, RED); p.put(21, 7, RED)
    return p


def melonknife():       # a melon slice
    p = icon(RED)
    p.circle(13, 12, 9, LIME)
    p.circle(13, 12, 7, RED, fill=True)
    for y in range(3, 12):                           # the top half is cut away: a half melon
        for x in range(2, 26):
            if y < 12 and p.im.getpixel((x, y))[:3] in (RED, LIME):
                p.im.putpixel((x, y), BG + (255,))
    p.rect(3, 12, 23, 12, WHT, fill=True)
    p.line(13, 12, 13, 5, WHT)
    for x, y in ((9, 15), (13, 16), (17, 15), (11, 18), (15, 18)):
        p.put(x, y, (40, 10, 20))
    p.line(19, 3, 15, 9, CYAN); p.line(20, 3, 16, 9, CYAN)
    return p


def stackfall():        # falling blocks
    p = icon(VIO)
    p.rect(11, 5, 15, 9, CYAN, fill=True)
    p.rect(11, 10, 15, 14, CYAN, fill=True)
    p.rect(6, 17, 10, 21, ORG, fill=True)
    p.rect(11, 17, 15, 21, ORG, fill=True)
    p.rect(16, 17, 20, 21, LIME, fill=True)
    return p


def trafficracer():     # a car from above
    p = icon(ORG)
    p.rect(10, 5, 17, 22, fill=True)
    p.rect(11, 9, 16, 12, CYAN, fill=True)
    p.rect(11, 17, 16, 19, CYAN, fill=True)
    for y in (7, 17):
        p.rect(8, y, 9, y + 3, WHT, fill=True)
        p.rect(18, y, 19, y + 3, WHT, fill=True)
    return p


def weather():
    p = icon(CYAN)
    p.circle(10, 10, 3, YEL, fill=True)
    for dx, dy in ((0, -6), (-6, 0), (-4, -4), (4, -4), (0, 6) if False else (-4, 4)):
        p.put(10 + dx, 10 + dy, YEL)
    p.circle(15, 17, 4, WHT, fill=True)
    p.circle(11, 18, 3, WHT, fill=True)
    p.circle(19, 18, 3, WHT, fill=True)
    p.rect(11, 18, 19, 21, WHT, fill=True)
    return p


def litesuite():
    p = icon(CYAN)
    p.rect(7, 4, 20, 23)
    for y in (8, 11, 14, 17):
        p.rect(10, y, 17, y, WHT, fill=True)
    p.put(7, 4, BG)
    return p


def connekt():
    p = icon(LIME)
    p.rect(4, 10, 14, 17)
    p.rect(12, 10, 23, 17)
    p.rect(12, 11, 14, 16, BG, fill=True)
    p.rect(10, 13, 17, 14, WHT, fill=True)
    return p


def family():           # a heart
    p = icon(PINK)
    for x, y in ((8, 8), (9, 7), (10, 7), (11, 8), (13, 9), (15, 8), (16, 7), (17, 7), (18, 8)):
        pass
    p.circle(10, 10, 4, fill=True)
    p.circle(17, 10, 4, fill=True)
    for y in range(12, 22):
        w = max(0, 21 - y)
        p.rect(13 - w, y, 14 + w, y, fill=True)
    p.rect(8, 8, 9, 9, WHT, fill=True)
    return p


def classcharts():      # a trophy-ish bar chart with a star
    p = icon(VIO)
    p.rect(6, 15, 9, 21, CYAN, fill=True)
    p.rect(12, 10, 15, 21, LIME, fill=True)
    p.rect(18, 13, 21, 21, ORG, fill=True)
    p.rect(12, 5, 15, 7, YEL, fill=True)
    p.put(13, 4, YEL); p.put(14, 4, YEL)
    return p


DRAW = {"files": files, "log": log, "settings": settings, "calculator": calculator, "blocksmith": blocksmith,
        "clock": clock, "browser": globe, "gallery": gallery, "taskmgr": taskmgr, "r3lay": r3lay, "camera": camera,
        "music": music, "brickfit": brickfit, "snake": snake, "melonknife": melonknife, "stackfall": stackfall,
        "trafficracer": trafficracer, "webkit": globe, "weather": weather, "litesuite": litesuite,
        "connekt": connekt, "family": family, "classcharts": classcharts}

if __name__ == "__main__":
    out = os.path.join(ROOT, "assets", "icon-packs", "arcade")
    os.makedirs(out, exist_ok=True)
    for n in L.NAMES:
        DRAW[n]().out().save(os.path.join(out, n + ".png"))
    print("arcade", len(L.NAMES), "icons ->", out)
    L.sheet("arcade", ROOT, bg=(10, 8, 24, 255))

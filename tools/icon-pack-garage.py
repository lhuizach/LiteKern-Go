"""Garage icon pack: every app is a car part, in classic sports-car paint (red, racing yellow, silver, deep green,
black, orange, blue), with a chrome glyph, a thin chrome bezel and a gloss sheen. No maker's name, crest or exact
model outline: the feel only. Usage: python tools/icon-pack-garage.py   (writes assets/icon-packs/garage/)"""
import math, os, sys
from PIL import Image, ImageDraw, ImageFilter, ImageChops

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import iconpack_lib as L
from iconpack_lib import Ctx, S, K

ROOT = os.path.dirname(HERE)
W = (255, 255, 255, 255)
CUT = (0, 0, 0, 0)


def p(v):
    return int(round(v * K))


def g():
    return Ctx(W, 46)


# --- the glyphs: white shapes on transparent (CUT erases) -----------------------------------------------------
def gauge(x, cx, cy, r, a0, a1, ticks, needle, major=0):
    x.arc(cx, cy, r, a0, a1, 40)
    for i in range(ticks + 1):
        a = math.radians(a0 + (a1 - a0) * i / ticks)
        l = 46 if (major and i % major == 0) else 26
        x.line([(cx + (r - 40) * math.cos(a), cy + (r - 40) * math.sin(a)),
                (cx + (r - 40 - l) * math.cos(a), cy + (r - 40 - l) * math.sin(a))], 18)
    a = math.radians(a0 + (a1 - a0) * needle)
    x.line([(cx, cy), (cx + (r - 70) * math.cos(a), cy + (r - 70) * math.sin(a))], 30)
    x.dot(cx, cy, 34)


def files():            # the glovebox: a lid with a latch
    x = g()
    x.rrect(280, 340, 744, 700, 60)
    x.line([(280, 440), (744, 440)])
    x.rrect(452, 380, 572, 410, 14, fill=W)
    x.dot(512, 560, 30)
    return x.finish()


def log():              # the diagnostic screen
    x = g()
    x.rrect(270, 330, 754, 694, 50)
    x.line([(350, 450), (440, 512), (350, 574)], 40)
    x.line([(490, 580), (640, 580)], 40)
    return x.finish()


def settings():         # an alloy wheel
    x = g()
    x.circle(512, 512, 240, 56)
    for i in range(5):
        a = math.radians(i * 72 - 90)
        x.line([(512 + 60 * math.cos(a), 512 + 60 * math.sin(a)), (512 + 205 * math.cos(a), 512 + 205 * math.sin(a))], 62)
    x.dot(512, 512, 52)
    x.dot(512, 512, 22, CUT)
    return x.finish()


def calculator():       # the trip computer
    x = g()
    x.rrect(290, 290, 734, 734, 56)
    x.rrect(340, 340, 684, 440, 18, fill=W)
    for r in range(2):
        for k in range(3):
            x.dot(400 + k * 112, 540 + r * 100, 30)
    return x.finish()


def blocksmith():       # a spanner
    x = g()
    x.line([(380, 650), (600, 430)], 74)
    x.circle(640, 390, 100, 56)
    x.dot(704, 326, 60, CUT)
    x.d.polygon([(x.p(640), x.p(390)), (x.p(760), x.p(270)), (x.p(790), x.p(380))], fill=CUT)
    x.circle(350, 680, 44, 40)
    return x.finish()


def clock():            # the rev counter, a redline at the end
    x = g()
    gauge(x, 512, 560, 270, 160, 380, 10, 0.55, 2)
    x.arc(512, 560, 270, 340, 380, 56, (255, 255, 255, 255))
    return x.finish()


def sat():              # the sat-nav: a big map pin over a route
    x = g()
    x.rrect(270, 300, 754, 724, 56, 40)
    x.d.polygon([(x.p(512), x.p(640)), (x.p(412), x.p(470)), (x.p(612), x.p(470))], fill=W)
    x.dot(512, 440, 100)
    x.dot(512, 440, 38, CUT)
    x.line([(340, 690), (420, 650)], 30)
    x.line([(604, 650), (684, 690)], 30)
    return x.finish()


def gallery():          # the rear-view mirror
    x = g()
    x.d.polygon([(x.p(270), x.p(420)), (x.p(754), x.p(420)), (x.p(700), x.p(640)), (x.p(324), x.p(640))], fill=W)
    x.line([(512, 640), (512, 720)], 50)
    x.line([(330, 600), (440, 500), (520, 570), (590, 510), (690, 600)], 30, CUT)
    return x.finish()


def taskmgr():          # the oil-pressure gauge
    x = g()
    gauge(x, 512, 590, 250, 190, 350, 6, 0.35, 3)
    x.line([(340, 740), (684, 740)], 40)
    return x.finish()


def r3lay():            # the aerial and its waves
    x = g()
    x.line([(512, 720), (512, 400)], 50)
    x.dot(512, 360, 38)
    for r in (110, 190):
        x.arc(512, 360, r, 215, 325, 36)
        x.arc(512, 360, r, 35, 145, 36)
    return x.finish()


def camera():           # a round headlight with its beams
    x = g()
    x.circle(430, 512, 190, 50)
    x.circle(430, 512, 100, 40)
    x.dot(430, 512, 34)
    for dy in (-130, 0, 130):
        x.line([(680, 512 + dy), (780, 512 + dy)], 36)
    return x.finish()


def music():            # the radio
    x = g()
    x.rrect(250, 360, 774, 664, 50)
    x.circle(360, 512, 62, 40)
    x.circle(664, 512, 62, 40)
    x.rrect(440, 450, 584, 574, 18, fill=W)
    return x.finish()


def brickfit():         # the radiator grille
    x = g()
    x.rrect(270, 330, 754, 694, 70)
    for i in range(5):
        x.line([(340, 400 + i * 56), (684, 400 + i * 56)], 26)
    return x.finish()


def snake():            # a winding road
    x = g()
    pts = [(300 + 424 * t / 30 * 0 + 150 * math.sin(t / 30 * math.pi * 2.2 + 0.3), 760 - t * 15) for t in range(31)]
    x.line(pts, 150)
    x.line(pts, 24, CUT)
    return x.finish()


def melonknife():       # a tyre with its cutters
    x = g()
    x.circle(512, 512, 220, 120)
    for i in range(3):
        a = math.radians(i * 120 - 90)
        x.d.polygon([(x.p(512 + 190 * math.cos(a - .12)), x.p(512 + 190 * math.sin(a - .12))),
                     (x.p(512 + 300 * math.cos(a)), x.p(512 + 300 * math.sin(a))),
                     (x.p(512 + 190 * math.cos(a + .12)), x.p(512 + 190 * math.sin(a + .12)))], fill=W)
    x.dot(512, 512, 60, CUT)
    return x.finish()


def stackfall():        # a stack of tyres
    x = g()
    for i, y in enumerate((300, 440, 580)):
        x.rrect(300, y, 724, y + 120, 60, fill=W)
        x.rrect(400, y + 36, 624, y + 84, 24, fill=CUT)
    return x.finish()


def trafficracer():     # the chequered flag
    x = g()
    x.line([(320, 290), (320, 760)], 50)
    for r in range(3):
        for k in range(4):
            if (r + k) % 2 == 0:
                x.d.rectangle((x.p(345 + k * 92), x.p(310 + r * 92), x.p(345 + k * 92 + 92), x.p(310 + r * 92 + 92)), fill=W)
    x.d.rectangle((x.p(345), x.p(310), x.p(345 + 368), x.p(310 + 276)), outline=W, width=x.p(20))
    return x.finish()


def weather():          # the windscreen, a wiper mid-sweep and rain
    x = g()
    x.d.polygon([(x.p(290), x.p(360)), (x.p(734), x.p(360)), (x.p(790), x.p(660)), (x.p(234), x.p(660))],
                outline=W, width=x.p(40))
    x.line([(512, 600), (630, 430)], 36)
    x.dot(512, 600, 36)
    for dx in (-130, -10, 110):
        x.d.polygon([(x.p(380 + dx), x.p(500)), (x.p(358 + dx), x.p(550)), (x.p(402 + dx), x.p(550))], fill=W)
    return x.finish()


def litesuite():        # the log book
    x = g()
    x.rrect(310, 270, 714, 754, 40)
    for y in (400, 490, 580):
        x.line([(390, y), (634, y)], 34)
    x.line([(390, 670), (520, 670)], 34)
    return x.finish()


def connekt():          # a chain
    x = g()
    x.rrect(240, 430, 540, 594, 82, 52)
    x.rrect(484, 430, 784, 594, 82, 52)
    return x.finish()


def family():           # the steering wheel
    x = g()
    x.circle(512, 512, 250, 60)
    x.line([(262, 512), (440, 512)], 54)
    x.line([(584, 512), (762, 512)], 54)
    x.line([(512, 560), (512, 760)], 54)
    x.dot(512, 512, 70)
    return x.finish()


def classcharts():      # the fuel gauge
    x = g()
    gauge(x, 512, 620, 250, 200, 340, 4, 0.7, 2)
    x.rrect(440, 690, 584, 760, 16, fill=W)
    return x.finish()


GLYPHS = {"files": files, "log": log, "settings": settings, "calculator": calculator, "blocksmith": blocksmith,
          "clock": clock, "browser": sat, "gallery": gallery, "taskmgr": taskmgr, "r3lay": r3lay, "camera": camera,
          "music": music, "brickfit": brickfit, "snake": snake, "melonknife": melonknife, "stackfall": stackfall,
          "trafficracer": trafficracer, "webkit": sat, "weather": weather, "litesuite": litesuite,
          "connekt": connekt, "family": family, "classcharts": classcharts}

# paint, and whether the chrome glyph is dark (on the light paints)
RED = ((225, 40, 50), (120, 10, 25), 0)
YELLOW = ((255, 214, 40), (225, 150, 0), 1)
SILVER = ((225, 229, 236), (140, 148, 162), 1)
GREEN = ((28, 120, 80), (5, 50, 32), 0)
BLACK = ((70, 72, 82), (16, 16, 20), 0)
ORANGE = ((255, 140, 40), (190, 60, 10), 0)
BLUE = ((60, 100, 200), (15, 30, 100), 0)
PAINT = {"files": BLACK, "log": GREEN, "settings": SILVER, "calculator": BLACK, "blocksmith": YELLOW, "clock": RED,
         "browser": BLUE, "gallery": SILVER, "taskmgr": ORANGE, "r3lay": GREEN, "camera": YELLOW, "music": RED,
         "brickfit": BLACK, "snake": GREEN, "melonknife": RED, "stackfall": BLACK, "trafficracer": SILVER,
         "webkit": BLUE, "weather": BLUE, "litesuite": GREEN, "connekt": ORANGE, "family": RED, "classcharts": YELLOW}


def paint(top, bot):
    box = (p(96), p(96), S - p(96), S - p(96))
    t = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(t)
    for y in range(box[1], box[3]):
        f = (y - box[1]) / (box[3] - box[1])
        d.line((0, y, S, y), fill=tuple(int(top[i] + (bot[i] - top[i]) * f) for i in range(3)) + (255,))
    mask = Image.new("L", (S, S), 0)
    ImageDraw.Draw(mask).rounded_rectangle(box, radius=p(200), fill=255)
    # a chrome bezel: a thin light line just inside the edge, and a darker one outside it
    rim = Image.new("L", (S, S), 0)
    ImageDraw.Draw(rim).rounded_rectangle((box[0] + p(14), box[1] + p(14), box[2] - p(14), box[3] - p(14)),
                                         radius=p(188), outline=255, width=p(7))
    t = Image.composite(Image.new("RGBA", (S, S), (235, 238, 245, 255)), t, rim.point(lambda v: v * 170 // 255))
    # sheen: a soft diagonal highlight across the top left
    sh = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    ImageDraw.Draw(sh).polygon([(p(96), p(96)), (p(700), p(96)), (p(96), p(560))], fill=(255, 255, 255, 46))
    sh = sh.filter(ImageFilter.GaussianBlur(p(20)))
    t = Image.alpha_composite(t, sh)
    t.putalpha(mask)
    return t


def chrome(mask_img, dark):
    """The glyph shape filled with a chrome gradient: bright band across the top, a dark one, then a bounce light."""
    a = mask_img.getchannel("A")
    c = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(c)
    stops = [(0.0, (255, 255, 255)), (0.42, (200, 206, 216)), (0.5, (70, 76, 90)), (0.72, (150, 158, 172)),
             (1.0, (235, 240, 248))]
    if dark:
        stops = [(0.0, (70, 74, 86)), (0.42, (40, 44, 54)), (0.5, (14, 16, 22)), (0.72, (44, 48, 60)), (1.0, (90, 96, 110))]
    for y in range(S):
        f = y / S
        for i in range(len(stops) - 1):
            if stops[i][0] <= f <= stops[i + 1][0]:
                u = (f - stops[i][0]) / (stops[i + 1][0] - stops[i][0])
                col = tuple(int(stops[i][1][k] + (stops[i + 1][1][k] - stops[i][1][k]) * u) for k in range(3))
                d.line((0, y, S, y), fill=col + (255,))
                break
    c.putalpha(a)
    return c


def make(name):
    top, bot, dark = PAINT[name]
    tile = paint(top, bot)
    glyph = GLYPHS[name]().resize((S, S), Image.LANCZOS)
    sh = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    sh.putalpha(glyph.getchannel("A").filter(ImageFilter.GaussianBlur(p(8))).point(lambda v: int(v * 0.6)))
    sh = ImageChops.offset(sh, 0, p(12))
    out = Image.alpha_composite(tile, sh)
    out = Image.alpha_composite(out, chrome(glyph, dark))
    return out.resize((1024, 1024), Image.LANCZOS)


if __name__ == "__main__":
    L.build("garage", {n: (lambda n=n: make(n)) for n in L.NAMES}, ROOT)
    L.sheet("garage", ROOT, bg=(40, 40, 46, 255))

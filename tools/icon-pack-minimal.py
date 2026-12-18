"""Minimal icon pack: one white line drawing on a flat dark tile, one stroke width throughout.
Usage: python tools/icon-pack-minimal.py   (writes assets/icon-packs/minimal/)"""
import math, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from iconpack_lib import Ctx, build, sheet

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TILE = (31, 32, 38, 255)
WHITE = (245, 246, 250, 255)
ACC = (96, 165, 250, 255)       # the one accent: a single small mark on some icons


def c():
    x = Ctx(WHITE, 40)
    x.tile(TILE)
    return x


def files():
    x = c()
    x.line([(300, 400), (300, 700), (724, 700), (724, 460), (520, 460), (470, 400), (300, 400)])
    return x.finish()


def log():
    x = c()
    x.line([(330, 380), (500, 512), (330, 644)])
    x.line([(560, 650), (720, 650)])
    return x.finish()


def settings():
    x = c()
    x.circle(512, 512, 78)
    for i in range(8):
        a = math.radians(i * 45)
        x.line([(512 + 150 * math.cos(a), 512 + 150 * math.sin(a)), (512 + 215 * math.cos(a), 512 + 215 * math.sin(a))])
    x.circle(512, 512, 158)
    return x.finish()


def calculator():
    x = c()
    x.rrect(310, 270, 714, 754, 50)
    x.line([(380, 360), (644, 360)])
    for r in range(3):
        for k in range(3):
            x.dot(400 + k * 112, 480 + r * 100, 16)
    return x.finish()


def blocksmith():
    x = c()
    x.rrect(300, 300, 480, 480, 26)
    x.rrect(544, 300, 724, 480, 26)
    x.rrect(420, 544, 600, 724, 26)
    return x.finish()


def clock():
    x = c()
    x.circle(512, 512, 220)
    x.line([(512, 512), (512, 370)])
    x.line([(512, 512), (610, 560)])
    return x.finish()


def globe():
    x = c()
    x.circle(512, 512, 220)
    x.d.ellipse((x.p(512 - 96), x.p(292), x.p(512 + 96), x.p(732)), outline=WHITE, width=x.p(40))
    x.line([(292, 512), (732, 512)])
    return x.finish()


def gallery():
    x = c()
    x.rrect(290, 320, 734, 704, 50)
    x.line([(320, 640), (450, 500), (540, 590), (610, 520), (704, 620)])
    x.circle(630, 420, 34)
    return x.finish()


def taskmgr():
    x = c()
    x.line([(290, 520), (400, 520), (450, 380), (540, 650), (610, 480), (734, 480)])
    return x.finish()


def r3lay():
    x = c()
    pts = [(512, 330), (360, 640), (664, 640)]
    x.line(pts + [pts[0]])
    for px, py in pts:
        x.circle(px, py, 50, 40, fill=TILE)
    return x.finish()


def camera():
    x = c()
    x.rrect(290, 360, 734, 690, 60)
    x.circle(512, 530, 90)
    x.line([(400, 360), (430, 310), (594, 310), (624, 360)])
    return x.finish()


def music():
    x = c()
    x.line([(430, 330), (430, 650)])
    x.line([(430, 330), (650, 290), (650, 610)])
    x.circle(370, 660, 60, 40)
    x.circle(590, 620, 60, 40)
    return x.finish()


def brickfit():
    x = c()
    for r in range(3):
        for k in range(3):
            if (r, k) == (2, 2):
                continue
            x.rrect(300 + k * 150, 300 + r * 150, 420 + k * 150, 420 + r * 150, 24)
    return x.finish()


def snake():
    x = c()
    pts = []
    for i in range(41):
        t = i / 40
        pts.append((512 + 150 * math.sin(t * math.pi * 2 + math.pi), 290 + t * 440))
    x.line(pts)
    x.dot(pts[-1][0] + 24, pts[-1][1] - 6, 11)
    return x.finish()


def melonknife():
    x = c()
    x.arc(512, 440, 210, 0, 180)
    x.line([(302, 440), (722, 440)])
    x.line([(512, 640), (512, 300)])
    x.line([(512, 300), (590, 250)])
    return x.finish()


def stackfall():
    x = c()
    x.rrect(300, 300, 420, 420, 22)
    x.rrect(300, 440, 420, 560, 22)
    x.rrect(300, 580, 420, 700, 22)
    x.rrect(440, 580, 560, 700, 22)
    x.rrect(580, 580, 700, 700, 22)
    return x.finish()


def trafficracer():
    x = c()
    x.rrect(400, 290, 624, 734, 90)
    x.line([(440, 420), (584, 420)])
    x.line([(440, 600), (584, 600)])
    x.line([(340, 400), (340, 470)])
    x.line([(684, 400), (684, 470)])
    x.line([(340, 580), (340, 650)])
    x.line([(684, 580), (684, 650)])
    return x.finish()


def cloud(x, cx, cy, grow):
    """The cloud's shapes grown by `grow`: drawn white then smaller in tile colour, they leave one outline."""
    for (ox, oy, r) in ((-70, 20, 70), (20, -20, 100), (95, 30, 62)):
        x.dot(cx + ox, cy + oy, r + grow, WHITE if grow else TILE)
    if grow:
        x.d.rounded_rectangle((x.p(cx - 130 - grow), x.p(cy + 20 - grow), x.p(cx + 150 + grow), x.p(cy + 92 + grow)),
                              radius=x.p(36 + grow), fill=WHITE)
    else:
        x.d.rounded_rectangle((x.p(cx - 130), x.p(cy + 20), x.p(cx + 150), x.p(cy + 92)), radius=x.p(36), fill=TILE)


def weather():
    x = c()
    x.circle(420, 400, 62)
    for i in range(8):
        a = math.radians(i * 45 - 90)
        x.line([(420 + 100 * math.cos(a), 400 + 100 * math.sin(a)), (420 + 140 * math.cos(a), 400 + 140 * math.sin(a))])
    cloud(x, 560, 590, 20)
    cloud(x, 560, 590, 0)
    return x.finish()


def litesuite():
    x = c()
    x.rrect(330, 270, 694, 754, 40)
    for y in (400, 490, 580):
        x.line([(400, y), (624, y)])
    x.line([(400, 670), (520, 670)])
    return x.finish()


def connekt():
    x = c()
    x.rrect(250, 430, 540, 594, 82)
    x.rrect(484, 430, 774, 594, 82)
    return x.finish()


def family():
    x = c()
    pts = []
    for i in range(61):
        t = math.radians(i * 6)
        pts.append((512 + 16 * 12 * math.sin(t) ** 3 * 1.0, 500 - (13 * math.cos(t) - 5 * math.cos(2 * t) - 2 * math.cos(3 * t) - math.cos(4 * t)) * 12))
    x.line(pts)
    return x.finish()


def classcharts():
    x = c()
    x.line([(330, 700), (330, 540)])
    x.line([(450, 700), (450, 420)])
    x.line([(570, 700), (570, 480)])
    x.line([(300, 740), (724, 740)])
    x.dot(680, 340, 22, ACC)
    return x.finish()


DRAW = {"files": files, "log": log, "settings": settings, "calculator": calculator, "blocksmith": blocksmith,
        "clock": clock, "browser": globe, "gallery": gallery, "taskmgr": taskmgr, "r3lay": r3lay, "camera": camera,
        "music": music, "brickfit": brickfit, "snake": snake, "melonknife": melonknife, "stackfall": stackfall,
        "trafficracer": trafficracer, "webkit": globe, "weather": weather, "litesuite": litesuite,
        "connekt": connekt, "family": family, "classcharts": classcharts}

if __name__ == "__main__":
    build("minimal", DRAW, ROOT)
    sheet("minimal", ROOT)

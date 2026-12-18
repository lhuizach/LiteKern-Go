"""Shared helpers for the icon packs (docs/ICON-PACKS-PLAN.md): a 1024 canvas drawn at 2x and shrunk to 112.
Coordinates are in 1024 units. Each pack script has a dict name -> function(ctx) and calls build()."""
import os
from PIL import Image, ImageDraw

K = 2
S = 1024 * K

NAMES = ["files", "log", "settings", "calculator", "blocksmith", "clock", "browser", "gallery", "taskmgr", "r3lay",
         "camera", "music", "brickfit", "snake", "melonknife", "stackfall", "trafficracer", "webkit", "weather",
         "litesuite", "connekt", "family", "classcharts"]


class Ctx:
    def __init__(self, fg, stroke=44):
        self.im = Image.new("RGBA", (S, S), (0, 0, 0, 0))
        self.d = ImageDraw.Draw(self.im)
        self.fg = fg
        self.w = stroke

    def p(self, v):
        return int(round(v * K))

    def tile(self, col, radius=200, inset=96):
        self.d.rounded_rectangle((self.p(inset), self.p(inset), S - self.p(inset), S - self.p(inset)),
                                 radius=self.p(radius), fill=col)

    def dot(self, x, y, r, col=None):
        self.d.ellipse((self.p(x - r), self.p(y - r), self.p(x + r), self.p(y + r)), fill=col or self.fg)

    def line(self, pts, w=None, col=None):
        """A polyline with round ends and joins."""
        w = w or self.w
        col = col or self.fg
        q = [(self.p(x), self.p(y)) for x, y in pts]
        self.d.line(q, fill=col, width=self.p(w), joint="curve")
        for x, y in pts[:1] + pts[-1:]:
            self.dot(x, y, w / 2, col)

    def circle(self, x, y, r, w=None, col=None, fill=None):
        w = w or self.w
        self.d.ellipse((self.p(x - r), self.p(y - r), self.p(x + r), self.p(y + r)),
                       outline=col or self.fg, width=self.p(w), fill=fill)

    def rrect(self, x0, y0, x1, y1, r, w=None, col=None, fill=None):
        w = w or self.w
        self.d.rounded_rectangle((self.p(x0), self.p(y0), self.p(x1), self.p(y1)), radius=self.p(r),
                                 outline=None if fill else (col or self.fg), width=self.p(w), fill=fill)

    def arc(self, x, y, r, a0, a1, w=None, col=None):
        w = w or self.w
        col = col or self.fg
        self.d.arc((self.p(x - r), self.p(y - r), self.p(x + r), self.p(y + r)), a0, a1, fill=col, width=self.p(w))
        import math
        for a in (a0, a1):
            self.dot(x + r * math.cos(math.radians(a)), y + r * math.sin(math.radians(a)), w / 2, col)

    def finish(self):
        return self.im.resize((1024, 1024), Image.LANCZOS)


def build(pack, draw, root):
    """draw: name -> function(Ctx). Writes assets/icon-packs/<pack>/<name>.png (112) and source/<name>-1024.png."""
    out = os.path.join(root, "assets", "icon-packs", pack)
    os.makedirs(os.path.join(out, "source"), exist_ok=True)
    missing = [n for n in NAMES if n not in draw]
    if missing:
        raise SystemExit("icon pack %s is missing: %s" % (pack, ", ".join(missing)))
    for n in NAMES:
        big = draw[n]()
        big.save(os.path.join(out, "source", n + "-1024.png"))
        big.resize((112, 112), Image.LANCZOS).save(os.path.join(out, n + ".png"))
    print(pack, len(NAMES), "icons ->", out)


def sheet(pack, root, bg=(24, 24, 28, 255)):
    """A contact sheet of the pack at 112 px, for checking."""
    out = os.path.join(root, "assets", "icon-packs", pack)
    cols = 6
    rows = (len(NAMES) + cols - 1) // cols
    im = Image.new("RGBA", (cols * 140 + 28, rows * 140 + 28), bg)
    for i, n in enumerate(NAMES):
        ic = Image.open(os.path.join(out, n + ".png")).convert("RGBA")
        im.alpha_composite(ic, (28 + i % cols * 140 - 14 + 14, 28 + i // cols * 140 - 14 + 14))
    im.convert("RGB").save(os.path.join(out, "sheet.png"))

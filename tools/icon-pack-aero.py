"""Aero icon pack (Frutiger Aero): glossy glass tiles in aqua, sky blue and lime, a white shine over the top half,
a few bubbles, a soft glow underneath, a white glyph with a shadow. The glyph shapes come from the Minimal pack's
drawings (thicker, no tile). Usage: python tools/icon-pack-aero.py   (writes assets/icon-packs/aero/)"""
import os, sys, importlib.util
from PIL import Image, ImageDraw, ImageFilter, ImageChops

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import iconpack_lib as L

ROOT = os.path.dirname(HERE)
spec = importlib.util.spec_from_file_location("minimal", os.path.join(HERE, "icon-pack-minimal.py"))
M = importlib.util.module_from_spec(spec)
spec.loader.exec_module(M)
M.TILE = (0, 0, 0, 0)               # the Minimal drawings' cut-outs erase instead of painting a tile colour
M.ACC = (255, 255, 255, 255)
M.WHITE = (255, 255, 255, 255)
M.c = lambda: L.Ctx(M.WHITE, 56)    # no tile, a bolder stroke

S = L.S
K = L.K
# (top, bottom) of each icon's glass
AQUA = ((120, 235, 245), (0, 150, 200))
SKY = ((140, 200, 255), (20, 100, 220))
LIME = ((190, 245, 110), (50, 170, 60))
TEAL = ((110, 240, 210), (0, 150, 140))
ORANGE = ((255, 215, 110), (235, 120, 20))
PINK = ((255, 170, 200), (220, 60, 130))
VIOLET = ((200, 170, 255), (110, 70, 220))
COLOURS = {"files": ORANGE, "log": SKY, "settings": SKY, "calculator": TEAL, "blocksmith": LIME, "clock": AQUA,
           "browser": SKY, "gallery": LIME, "taskmgr": TEAL, "r3lay": VIOLET, "camera": PINK, "music": PINK,
           "brickfit": ORANGE, "snake": LIME, "melonknife": PINK, "stackfall": VIOLET, "trafficracer": ORANGE,
           "webkit": AQUA, "weather": SKY, "litesuite": SKY, "connekt": TEAL, "family": PINK, "classcharts": VIOLET}


def p(v):
    return int(round(v * K))


def gradient(top, bot, box):
    x0, y0, x1, y1 = box
    g = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(g)
    h = y1 - y0
    for y in range(y0, y1):
        t = (y - y0) / h
        d.line((0, y, S, y), fill=tuple(int(top[i] + (bot[i] - top[i]) * t) for i in range(3)) + (255,))
    return g


def glass(colours):
    box = (p(96), p(96), S - p(96), S - p(96))
    mask = Image.new("L", (S, S), 0)
    ImageDraw.Draw(mask).rounded_rectangle(box, radius=p(230), fill=255)
    tile = gradient(colours[0], colours[1], box)
    # a bright rim just inside the edge
    rim = Image.new("L", (S, S), 0)
    ImageDraw.Draw(rim).rounded_rectangle(box, radius=p(230), outline=255, width=p(10))
    rim = ImageChops.multiply(rim, Image.new("L", (S, S), 150))
    white = Image.new("RGBA", (S, S), (255, 255, 255, 255))
    tile = Image.composite(white, tile, rim)
    # a glow from below
    glow = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    ImageDraw.Draw(glow).ellipse((p(200), p(640), p(824), p(1000)), fill=colours[0] + (130,))
    glow = glow.filter(ImageFilter.GaussianBlur(p(60)))
    tile = Image.alpha_composite(tile, glow)
    # bubbles
    bub = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    bd = ImageDraw.Draw(bub)
    for x, y, r, a in ((250, 760, 46, 70), (330, 830, 26, 60), (760, 790, 36, 60), (700, 690, 18, 55)):
        bd.ellipse((p(x - r), p(y - r), p(x + r), p(y + r)), fill=(255, 255, 255, a), outline=(255, 255, 255, a + 70),
                   width=p(4))
    tile = Image.alpha_composite(tile, bub)
    # the shine: a curved white sheet over the top half
    shine = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    sd = ImageDraw.Draw(shine)
    for i in range(p(300)):                      # white fading downwards
        t = i / p(300)
        sd.line((0, p(110) + i, S, p(110) + i), fill=(255, 255, 255, int(150 * (1 - t) ** 1.3)))
    cut = Image.new("L", (S, S), 0)
    ImageDraw.Draw(cut).ellipse((p(-120), p(60), p(1144), p(620)), fill=255)    # its lower edge curves
    shine.putalpha(ImageChops.multiply(shine.getchannel("A"), cut))
    tile = Image.alpha_composite(tile, shine)
    tile.putalpha(mask)
    return tile


def make(name):
    tile = glass(COLOURS[name])
    glyph = M.DRAW[name]()                       # 1024 RGBA, white strokes on transparent
    glyph = glyph.resize((S, S), Image.LANCZOS)
    shadow = Image.new("RGBA", (S, S), (0, 40, 90, 0))
    a = glyph.getchannel("A").filter(ImageFilter.GaussianBlur(p(10)))
    shadow.putalpha(a.point(lambda v: int(v * 0.55)))
    shadow = ImageChops.offset(shadow, 0, p(14))
    out = Image.alpha_composite(tile, shadow)
    out = Image.alpha_composite(out, glyph)
    return out.resize((1024, 1024), Image.LANCZOS)


if __name__ == "__main__":
    L.build("aero", {n: (lambda n=n: make(n)) for n in L.NAMES}, ROOT)
    L.sheet("aero", ROOT, bg=(205, 232, 250, 255))

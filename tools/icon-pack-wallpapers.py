"""The icon packs' matching wallpapers (720x1280): assets/icon-packs/<pack>/wallpaper.png.
Aero: a bright sky over green hills with soft bubbles. Garage: a garage at night, light bars over a glossy floor.
Minimal: a quiet dark gradient. Arcade: a pixel-art sunset over a neon grid.
Usage: python tools/icon-pack-wallpapers.py"""
import math, os, random
from PIL import Image, ImageDraw, ImageFilter

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
W, H = 720, 1280


def vgrad(w, h, stops):
    im = Image.new("RGB", (w, h))
    d = ImageDraw.Draw(im)
    for y in range(h):
        f = y / (h - 1)
        for i in range(len(stops) - 1):
            if stops[i][0] <= f <= stops[i + 1][0]:
                u = (f - stops[i][0]) / (stops[i + 1][0] - stops[i][0])
                d.line((0, y, w, y), fill=tuple(int(stops[i][1][k] + (stops[i + 1][1][k] - stops[i][1][k]) * u) for k in range(3)))
                break
    return im


def aero():
    im = vgrad(W, H, [(0, (24, 90, 190)), (0.5, (60, 140, 220)), (0.7, (110, 180, 240)), (1, (130, 195, 245))])
    ov = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(ov)
    # hills
    for base, col, amp, ph in ((900, (110, 200, 80), 60, 0.3), (980, (70, 170, 60), 70, 1.6), (1080, (40, 140, 50), 50, 2.6)):
        pts = [(x, base + amp * math.sin(x / 180 + ph)) for x in range(0, W + 10, 10)]
        d.polygon(pts + [(W, H), (0, H)], fill=col + (255,))
    im = Image.alpha_composite(im.convert("RGBA"), ov)
    # light: a soft sun glow and a streak
    g = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    gd = ImageDraw.Draw(g)
    gd.ellipse((460, 60, 860, 420), fill=(255, 255, 240, 110))
    gd.polygon([(0, 260), (W, 100), (W, 150), (0, 320)], fill=(255, 255, 255, 34))
    g = g.filter(ImageFilter.GaussianBlur(60))
    im = Image.alpha_composite(im, g)
    # bubbles
    b = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    bd = ImageDraw.Draw(b)
    rnd = random.Random(4)
    for _ in range(18):
        x, y, r = rnd.randint(0, W), rnd.randint(200, 1000), rnd.randint(14, 60)
        bd.ellipse((x - r, y - r, x + r, y + r), fill=(255, 255, 255, 30), outline=(255, 255, 255, 110), width=3)
        bd.ellipse((x - r * 0.5, y - r * 0.6, x - r * 0.1, y - r * 0.25), fill=(255, 255, 255, 120))
    im = Image.alpha_composite(im, b.filter(ImageFilter.GaussianBlur(1)))
    return im.convert("RGB")


def garage():
    im = vgrad(W, H, [(0, (14, 14, 18)), (0.55, (30, 30, 36)), (0.6, (20, 20, 24)), (1, (8, 8, 10))])
    ov = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(ov)
    # the light bars on the ceiling, in perspective
    for i, y in enumerate((90, 200, 290, 365, 425)):
        w = 520 - i * 90
        d.rounded_rectangle((W / 2 - w / 2, y, W / 2 + w / 2, y + 16 - i * 2), radius=8, fill=(235, 240, 255, 255))
    glow = ov.filter(ImageFilter.GaussianBlur(26))
    im = Image.alpha_composite(im.convert("RGBA"), glow)
    im = Image.alpha_composite(im, ov)
    # the floor: their reflections, blurred and dim
    refl = ov.transpose(Image.FLIP_TOP_BOTTOM).crop((0, H - 760, W, H - 280)).filter(ImageFilter.GaussianBlur(14))
    a = refl.getchannel("A").point(lambda v: v * 70 // 255)
    refl.putalpha(a)
    im.alpha_composite(refl, (0, 780))
    # a red racing stripe across the floor
    st = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    sd = ImageDraw.Draw(st)
    sd.polygon([(300, 760), (420, 760), (620, H), (380, H)], fill=(200, 20, 30, 150))
    sd.polygon([(440, 760), (470, 760), (700, H), (650, H)], fill=(230, 230, 235, 90))
    im = Image.alpha_composite(im, st.filter(ImageFilter.GaussianBlur(2)))
    # a vignette
    v = Image.new("L", (W, H), 0)
    ImageDraw.Draw(v).ellipse((-300, -200, W + 300, H + 200), fill=255)
    v = v.filter(ImageFilter.GaussianBlur(120))
    im = Image.composite(im, Image.new("RGBA", (W, H), (0, 0, 0, 255)), v)
    return im.convert("RGB")


def minimal():
    im = vgrad(W, H, [(0, (34, 36, 44)), (1, (16, 20, 34))])
    rnd = random.Random(7)
    px = im.load()
    for _ in range(40000):                       # a faint grain, so the gradient doesn't band
        x, y = rnd.randrange(W), rnd.randrange(H)
        r, g, b = px[x, y]
        k = rnd.choice((-3, 3))
        px[x, y] = (max(0, r + k), max(0, g + k), max(0, b + k))
    return im


def arcade():
    w, h = W // 4, H // 4                        # drawn in big pixels
    im = vgrad(w, h, [(0, (20, 8, 50)), (0.35, (90, 20, 110)), (0.52, (240, 70, 140)), (0.56, (40, 10, 60)), (1, (10, 4, 26))])
    d = ImageDraw.Draw(im)
    rnd = random.Random(3)
    for _ in range(60):                          # stars
        d.point((rnd.randrange(w), rnd.randrange(int(h * 0.4))), fill=(255, 255, 255) if rnd.random() < 0.5 else (180, 160, 255))
    cx, cy, r = w // 2, int(h * 0.47), 40        # the sun, cut by bands
    for y in range(cy - r, cy + 1):
        for x in range(cx - r, cx + r + 1):
            if (x - cx) ** 2 + (y - cy) ** 2 <= r * r:
                f = (y - (cy - r)) / r
                band = y > cy - r * 0.55 and (y - cy) % 6 in (0, 1) and f > 0.4
                if not band:
                    d.point((x, y), fill=(255, int(220 - 140 * f), int(80 + 60 * f)))
    hz = int(h * 0.54)                           # the neon grid floor
    for i in range(-12, 13):
        d.line((cx + i * 4, hz, cx + i * 40, h), fill=(255, 60, 200))
    y, step = hz, 2
    while y < h:
        d.line((0, y, w, y), fill=(120, 230, 255) if y > hz + 2 else (255, 60, 200))
        step += 1.6
        y += int(step)
    big = im.resize((W, H), Image.NEAREST)
    return big


if __name__ == "__main__":
    for name, fn in (("aero", aero), ("garage", garage), ("minimal", minimal), ("arcade", arcade)):
        out = os.path.join(ROOT, "assets", "icon-packs", name, "wallpaper.png")
        fn().save(out)
        print(out)

#!/usr/bin/env python3
# Go's product film: the frames. Real Go screens and real Go motion (tools/film/shoot.py, in build/film/shots)
# on a rendered phone, with springs, light sweeps, depth of field and Figtree type. Cuts are on the beats of
# tools/film/music.py (128 BPM, 8 bars, 15.0 s). Needs Pillow only.
#   python tools/film/render.py OUTDIR [--fps 30] [--size 720x1280] [--frames A-B] [--jobs N]
# The phone is a promo mockup (a plain rounded slab), not a Go feature and not any real phone's design.
import bisect, glob, math, os, sys
from concurrent.futures import ProcessPoolExecutor
from functools import lru_cache

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

W, H = 720, 1280
BPM = 128
BEAT = 60 / BPM
BAR = 4 * BEAT
LENGTH = 8 * BAR
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SHOTS = os.path.join(ROOT, "build/film/shots")
FONT = os.path.join(ROOT, "assets/fonts/Figtree.ttf")
GLD = os.path.join(ROOT, "tools/film/gld-road.png")     # a frame from lkx-gld, Traffic Racer's real 3D renderer (23 Nov)
BLUE = (0x35, 0x84, 0xE4)
WHITE = (255, 255, 255)
GREY = (160, 166, 178)


def at(bar, beat=0.0):
    return bar * BAR + beat * BEAT


# --- motion ------------------------------------------------------------------------------------------

def spring(t, f=1.8, z=0.55):
    """0 -> 1 with a little overshoot, like Go's panels settling."""
    if t <= 0:
        return 0.0
    w = 2 * math.pi * f
    wd = w * math.sqrt(1 - z * z)
    return 1 - math.exp(-z * w * t) * (math.cos(wd * t) + z * w / wd * math.sin(wd * t))


def ease(t):
    t = max(0.0, min(1.0, t))
    return t * t * (3 - 2 * t)


def ease_out(t):
    t = max(0.0, min(1.0, t))
    return 1 - (1 - t) ** 3


def ease_in(t):
    t = max(0.0, min(1.0, t))
    return t ** 3


def mix(a, b, u):
    if isinstance(a, tuple):
        return tuple(mix(x, y, u) for x, y in zip(a, b))
    return a + (b - a) * u


def win(t, a, b):
    """How far t is through [a, b], 0..1."""
    return max(0.0, min(1.0, (t - a) / (b - a)))


# --- pictures ----------------------------------------------------------------------------------------

@lru_cache(48)
def img(name):
    p = name if os.path.isabs(name) else os.path.join(SHOTS, name)
    return Image.open(p).convert("RGB")


@lru_cache(32)
def rec(name):
    fs = sorted(glob.glob(os.path.join(SHOTS, name, "*.png")))
    return [int(os.path.basename(f)[:-4]) for f in fs], fs


def rec_at(name, tau, speed=1.0, skip=0):
    """The recording's frame tau seconds (film time) after its start, played `speed` times as fast;
    `skip` ms of the recording's start are left out."""
    ts, fs = rec(name)
    want = ts[0] + skip + max(0.0, tau) * speed * 1000
    i = max(0, bisect.bisect_right(ts, want) - 1)
    return fs[i]


def unlock_at(tau):
    """The unlock flick: the lock screen a moment, the drag sped up, the home screen rising as it does."""
    ts, fs = rec("unlock-swipe")
    if tau < 0.08:
        ms = 0
    elif tau < 0.26:
        ms = (tau - 0.08) / 0.18 * 440
    else:
        ms = 440 + (tau - 0.26) * 1000
    return rec_at("unlock-swipe", 0, skip=ms)


def burst(prefix, n, gap, tau):
    """A burst of stills taken `gap` seconds apart, as a clip."""
    i = min(n - 1, max(0, int(tau / gap)))
    return "%s%02d.png" % (prefix, i)


@lru_cache(1)
def gld_portrait():
    """Traffic Racer's road from its GPU helper, laid into the portrait screen the way the game draws
    landscape (turned a quarter, as the PC's own shot of its menu is)."""
    road = Image.open(GLD).convert("RGB")
    w = 720 * road.width // road.height
    road = road.resize((max(1280, w), 720), Image.LANCZOS)
    x0 = (road.width - 1280) // 2
    road = road.crop((x0, 0, x0 + 1280, 720))
    return road.transpose(Image.ROTATE_270)


def screen_of(name):
    if name == "gld":
        return gld_portrait()
    return img(name)


@lru_cache(16)
def dof(name, dark=0.42):
    """The same screen, out of focus and dim: what's behind the phone."""
    im = screen_of(name).resize((90, 160), Image.BILINEAR).filter(ImageFilter.GaussianBlur(6))
    im = im.resize((W, H), Image.BICUBIC)
    return Image.blend(Image.new("RGB", (W, H), (0, 0, 0)), im, dark)


@lru_cache(1)
def glow_sprite():
    s = 256
    im = Image.new("L", (s, s), 0)
    d = ImageDraw.Draw(im)
    for r in range(s // 2, 0, -2):
        a = int(255 * (1 - r / (s / 2)) ** 2.2)
        d.ellipse([s / 2 - r, s / 2 - r, s / 2 + r, s / 2 + r], fill=a)
    return im.filter(ImageFilter.GaussianBlur(4))


@lru_cache(1)
def vignette():
    im = Image.new("L", (W // 4, H // 4), 0)
    d = ImageDraw.Draw(im)
    for k in range(40):
        u = k / 40
        d.rectangle([u * 30, u * 50, W // 4 - u * 30, H // 4 - u * 50], fill=int(255 * min(1, u * 1.3)))
    return im.filter(ImageFilter.GaussianBlur(14)).resize((W, H), Image.BICUBIC)


@lru_cache(1)
def screen_mask():
    m = Image.new("L", (W * 2, H * 2), 0)
    ImageDraw.Draw(m).rounded_rectangle([0, 0, W * 2 - 1, H * 2 - 1], radius=72 * 2, fill=255)
    return m.resize((W, H), Image.LANCZOS)


@lru_cache(1)
def sweep_strip():
    """A soft diagonal band of light, wider than the screen, moved across it."""
    im = Image.new("L", (W * 3, 8), 0)
    d = ImageDraw.Draw(im)
    for x in range(W * 3):
        u = (x - W * 1.5) / 110
        d.line([(x, 0), (x, 8)], fill=int(255 * math.exp(-u * u)))
    return im.resize((W * 3, H * 2))


def light_sweep(src, u, strength=0.32):
    """src with a band of light at position u (0: off the left, 1: off the right)."""
    if u <= 0 or u >= 1:
        return src
    band = sweep_strip().rotate(22, resample=Image.BILINEAR, expand=False)
    x0 = int(mix(W * 2.2, -W * 0.2, u))
    m = band.crop((x0 - W, (band.height - src.height) // 2, x0 - W + src.width, (band.height - src.height) // 2 + src.height))
    m = m.resize(src.size).point(lambda v: int(v * strength))
    return Image.composite(Image.new("RGB", src.size, WHITE), src, m)


# --- type --------------------------------------------------------------------------------------------

@lru_cache(512)
def font(size, weight):
    f = ImageFont.truetype(FONT, size)
    f.set_variation_by_axes([weight])
    return f


@lru_cache(128)
def text(spec, size, weight, track=0.0):
    """spec: ((string, rgb), ...) drawn in a row; track is extra space between letters, in ems."""
    f = font(size, weight)
    chars = [(ch, col) for s, col in spec for ch in s]
    xs, x = [], 0.0
    for k, (ch, _) in enumerate(chars):
        if ch == "." and k and chars[k - 1][0] in "YTVWy":
            x -= 0.08 * size
        xs.append(x)
        x += f.getlength(ch) + track * size
    width = int(x - track * size) + size // 2
    asc, desc = f.getmetrics()
    im = Image.new("RGBA", (width, asc + desc + size // 4), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    for (ch, col), cx in zip(chars, xs):
        d.text((size // 4 + cx, size // 8), ch, font=f, fill=col + (255,))
    box = im.getbbox() or (0, 0, 1, 1)
    top = size // 8 + f.getbbox("H")[1]                 # cap height to descender: the same for every word
    bottom = size // 8 + f.getbbox("g")[3]
    return im.crop((box[0], top, box[2], bottom))


def put(frame, timg, cx, cy, scale=1.0, alpha=1.0, blur=0.0):
    if alpha <= 0.01 or scale <= 0.01:
        return
    im = timg
    if abs(scale - 1) > 0.002:
        im = im.resize((max(1, int(im.width * scale)), max(1, int(im.height * scale))), Image.BICUBIC)
    if blur > 0.3:
        pad = int(blur * 3)
        big = Image.new("RGBA", (im.width + 2 * pad, im.height + 2 * pad), (0, 0, 0, 0))
        big.paste(im, (pad, pad))
        im = big.filter(ImageFilter.GaussianBlur(blur))
    if alpha < 0.999:
        a = im.getchannel("A").point(lambda v: int(v * alpha))
        im = im.copy()
        im.putalpha(a)
    frame.alpha_composite(im, (int(cx - im.width / 2), int(cy - im.height / 2)))


# --- the phone ---------------------------------------------------------------------------------------

def rot(yaw, pitch, roll):
    cy, sy = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
    cp, sp = math.cos(math.radians(pitch)), math.sin(math.radians(pitch))
    cr, sr = math.cos(math.radians(roll)), math.sin(math.radians(roll))
    ry = [[cy, 0, sy], [0, 1, 0], [-sy, 0, cy]]
    rx = [[1, 0, 0], [0, cp, -sp], [0, sp, cp]]
    rz = [[cr, -sr, 0], [sr, cr, 0], [0, 0, 1]]

    def mul(a, b):
        return [[sum(a[i][k] * b[k][j] for k in range(3)) for j in range(3)] for i in range(3)]
    return mul(rz, mul(rx, ry))


def apply(m, p):
    return tuple(sum(m[i][k] * p[k] for k in range(3)) for i in range(3))


K = 2600.0      # the camera's distance, in screen pixels: a long lens, gentle perspective


def proj(m, p, cx, cy, s):
    x, y, z = apply(m, p)
    d = K / (K + z)
    return cx + s * x * d, cy + s * y * d, z


def rrect(w, h, r, seg=9):
    pts, nrm = [], []
    for (ox, oy), a0 in (((w / 2 - r, -h / 2 + r), -90), ((w / 2 - r, h / 2 - r), 0),
                         ((-w / 2 + r, h / 2 - r), 90), ((-w / 2 + r, -h / 2 + r), 180)):
        for k in range(seg + 1):
            a = math.radians(a0 + 90 * k / seg)
            pts.append((ox + r * math.cos(a), oy + r * math.sin(a)))
            nrm.append((math.cos(a), math.sin(a)))
    return pts, nrm


def solve(a, b):
    n = len(b)
    m = [row[:] + [b[i]] for i, row in enumerate(a)]
    for c in range(n):
        p = max(range(c, n), key=lambda r: abs(m[r][c]))
        m[c], m[p] = m[p], m[c]
        for r in range(n):
            if r != c and m[c][c]:
                f = m[r][c] / m[c][c]
                for k in range(c, n + 1):
                    m[r][k] -= f * m[c][k]
    return [m[i][n] / m[i][i] for i in range(n)]


def persp(dst, src):
    a, b = [], []
    for (x, y), (u, v) in zip(dst, src):
        a.append([x, y, 1, 0, 0, 0, -u * x, -u * y])
        b.append(u)
        a.append([0, 0, 0, x, y, 1, -v * x, -v * y])
        b.append(v)
    return solve(a, b)


LIGHT = (-0.45, -0.75, -0.5)
_l = math.sqrt(sum(v * v for v in LIGHT))
LIGHT = tuple(v / _l for v in LIGHT)


def phone(frame, screen, cx, cy, s, yaw=0.0, pitch=0.0, roll=0.0, sweep=-1.0, shadow=0.55, body=True,
          focus=0.0, alpha=1.0):
    """The phone: a rounded slab with a 720x1280 screen showing `screen` (an RGB image)."""
    T, bez = (62.0, 24.0) if body else (0.0, 0.0)
    bw, bh, br = W + 2 * bez, H + 2 * bez, 72 + bez
    m = rot(yaw, pitch, roll)
    out, nrm = rrect(bw, bh, br)
    front = [proj(m, (x, y, -T / 2), cx, cy, s) for x, y in out]
    back = [proj(m, (x, y, T / 2), cx, cy, s) for x, y in out]
    allp = front + back
    x0 = max(0, int(min(p[0] for p in allp)) - 4)
    y0 = max(0, int(min(p[1] for p in allp)) - 4)
    x1 = min(W, int(max(p[0] for p in allp)) + 5)
    y1 = min(H, int(max(p[1] for p in allp)) + 5)
    if x1 <= x0 or y1 <= y0:
        return
    layer = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    # the shadow, soft, below and behind
    if shadow > 0:
        sm = Image.new("L", (W // 4, H // 4), 0)
        off = 70 * s
        ImageDraw.Draw(sm).polygon([((p[0]) / 4, (p[1] + off) / 4) for p in front], fill=int(255 * shadow))
        sm = sm.filter(ImageFilter.GaussianBlur(10 + 10 * s)).resize((W, H), Image.BILINEAR)
        layer.paste((0, 0, 0, 255), (0, 0), sm)
    bwid, bhei = x1 - x0, y1 - y0
    if body:
        ss = 2
        bl = Image.new("RGBA", (bwid * ss, bhei * ss), (0, 0, 0, 0))
        d = ImageDraw.Draw(bl)
        cam = (0.0, 0.0, -K)
        quads = []
        n = len(out)
        for i in range(n):
            j = (i + 1) % n
            nx, ny = (nrm[i][0] + nrm[j][0]) / 2, (nrm[i][1] + nrm[j][1]) / 2
            nn = apply(m, (nx, ny, 0.0))
            c = apply(m, ((out[i][0] + out[j][0]) / 2, (out[i][1] + out[j][1]) / 2, 0.0))
            if sum(nn[k] * (cam[k] - c[k]) for k in range(3)) <= 0:
                continue
            lit = max(0.0, sum(nn[k] * LIGHT[k] for k in range(3)))
            spec = lit ** 12
            g = 0.22 + 0.62 * lit
            col = (int(min(255, 70 * g + 200 * spec)), int(min(255, 74 * g + 200 * spec)), int(min(255, 84 * g + 205 * spec)))
            quads.append((c[2], [front[i], front[j], back[j], back[i]], col))
        for _, q, col in sorted(quads, key=lambda q: -q[0]):
            d.polygon([((p[0] - x0) * ss, (p[1] - y0) * ss) for p in q], fill=col + (255,))
        poly = [((p[0] - x0) * ss, (p[1] - y0) * ss) for p in front]
        d.polygon(poly, fill=(12, 13, 16, 255))
        d.line(poly + [poly[0]], fill=(120, 128, 145, 150), width=2 * ss)
        bl = bl.resize((bwid, bhei), Image.LANCZOS)
        layer.alpha_composite(bl, (x0, y0))
    # the screen
    z = -T / 2 - 0.5
    corners = [proj(m, (x, y, z), cx, cy, s) for x, y in ((-W / 2, -H / 2), (W / 2, -H / 2), (W / 2, H / 2), (-W / 2, H / 2))]
    span = max(math.dist(corners[0][:2], corners[1][:2]) / W, math.dist(corners[1][:2], corners[2][:2]) / H)
    src = light_sweep(screen, sweep) if 0 < sweep < 1 else screen
    msk = screen_mask()
    k = 1.0
    if span < 0.92:
        k = max(0.2, span * 1.08)
        src = src.resize((int(W * k), int(H * k)), Image.LANCZOS)
        msk = msk.resize(src.size, Image.LANCZOS)
    sw, sh = src.size
    co = persp([(p[0] - x0, p[1] - y0) for p in corners], [(0, 0), (sw, 0), (sw, sh), (0, sh)])
    warped = src.transform((bwid, bhei), Image.PERSPECTIVE, co, Image.BICUBIC)
    wm = msk.transform((bwid, bhei), Image.PERSPECTIVE, co, Image.BILINEAR)
    region = layer.crop((x0, y0, x1, y1))
    region.paste(warped, (0, 0), wm)
    layer.paste(region, (x0, y0))
    if focus > 0.3:
        layer = layer.filter(ImageFilter.GaussianBlur(focus))
    if alpha < 0.999:
        layer.putalpha(layer.getchannel("A").point(lambda v: int(v * alpha)))
    frame.alpha_composite(layer)


def flat(frame, screen, alpha=1.0):
    """The screen filling the frame, as the phone itself shows it."""
    if alpha >= 0.999:
        frame.paste(screen.convert("RGBA"), (0, 0))
    else:
        frame.alpha_composite(Image.blend(frame.convert("RGB"), screen, alpha).convert("RGBA"))


# --- the scenes --------------------------------------------------------------------------------------

def background(frame, t, glow=1.0, hue=BLUE, under=None, under_a=0.0):
    base = Image.new("RGB", (W, H), (7, 8, 11))
    if under is not None and under_a > 0:
        base = Image.blend(base, dof(under), min(1.0, under_a))
    g = glow_sprite()
    for (gx, gy, gs, ga) in ((200 + 80 * math.sin(t * 0.7), 380 + 60 * math.cos(t * 0.5), 2.8, 0.55),
                             (560 + 60 * math.cos(t * 0.6), 1000 + 70 * math.sin(t * 0.4), 3.2, 0.40)):
        sz = int(256 * gs)
        gm = g.resize((sz, sz), Image.BILINEAR).point(lambda v, a=ga * glow: int(v * a))
        layer = Image.new("RGB", (sz, sz), hue)
        base.paste(ImageChops.add(base.crop((int(gx - sz / 2), int(gy - sz / 2), int(gx + sz / 2), int(gy + sz / 2))),
                                  Image.composite(layer, Image.new("RGB", (sz, sz)), gm)),
                   (int(gx - sz / 2), int(gy - sz / 2)))
    frame.paste(base.convert("RGBA"), (0, 0))


def darken_edges(frame, amount=0.55):
    v = vignette().point(lambda x: int(255 - (255 - x) * amount))
    black = Image.new("RGBA", (W, H), (0, 0, 0, 255))
    frame.paste(Image.composite(frame, black, v), (0, 0))


# Bar 0: the phone rises.  Bar 1: into the screen, unlock, home paging.  Bar 2: control centre, folder.
# Bars 3-4: the games.  Bar 5: camera, video, gallery, music.  Bar 6: "12".  Bar 7: "Made for you."

GAMES = [   # (start beat from bar 3, beats, label)
    (0, 1, "Traffic Racer"), (1, 1, "Traffic Racer"), (2, 1, "Melon Knife"), (3, 1, "Melon Knife"),
    (4, 1.5, "Stackfall"), (5.5, 1, "Brickfit"), (6.5, 1.5, "Snake"),
]


def game_screen(k, tau):
    if k == 0:
        return "trafficracer-menu.png"
    if k == 1:
        return "gld"
    if k == 2:
        if tau < 0.08:
            ms = tau * 1750
        elif tau < 0.17:
            ms = 140 + (tau - 0.08) / 0.09 * 420
        else:
            ms = 560 + (tau - 0.17) * 1000
        return rec_at("appopen-open", 0, skip=ms)
    if k == 3:
        return burst("melonknife-play", 8, 0.09, tau)
    if k == 4:
        return burst("stackfall-play", 6, 0.13, tau)
    if k == 5:
        return "brickfit-play.png"
    return burst("snake-play", 4, 0.17, tau)


def render(t):
    frame = Image.new("RGBA", (W, H), (0, 0, 0, 255))
    b0, b1, b2, b3, b5, b6, b7 = at(1), at(2), at(3), at(3), at(5), at(6), at(7)

    if t < b1:
        # ---- the hero: the phone rises and turns, lock screen on; "Say hello to Go."
        u = spring(t - 0.05, 0.75, 0.62)
        push = ease(win(t, at(0, 3.4), b0 + 0.28))
        glow = ease(win(t, 0, 0.9)) * (1 - push * 0.6)
        if t < b0 + 0.33:
            background(frame, t, glow)
            yaw, pitch, roll = mix(-62, -14, u), mix(32, 7, u), mix(9, -2, u)
            cy = mix(1950, 905, u)
            s = 0.52
            if push > 0:
                yaw, pitch, roll = mix(yaw, 0, push), mix(pitch, 0, push), mix(roll, 0, push)
                cy, s = mix(cy, 640, push), mix(s, 1.0, push)
            scr = img("lock-still.png") if t < b0 else img(unlock_at(t - b0))
            phone(frame, scr, 360, cy, s, yaw, pitch, roll, sweep=win(t, 0.85, 1.65), shadow=0.6 * (1 - push))
            for line, (spec, size, wt, y, t0) in enumerate((
                    ((("Say hello to", WHITE),), 60, 520, 185, at(0, 1)),
                    ((("Go", WHITE), (".", BLUE)), 170, 800, 315, at(0, 2)))):
                v = spring(t - t0, 2.0, 0.5)
                out = ease_in(win(t, at(0, 3.1), at(0, 3.75)))
                put(frame, text(spec, size, wt, -0.02), 360, y + (1 - v) * 60 - out * 160,
                    scale=mix(1.18, 1.0, v) if line else 1.0, alpha=min(1, v * 1.4) * (1 - out))
            return frame
        # ---- the screen is the frame now: the unlock swipe plays, then a pull back to home paging
        pull = spring(t - at(1, 2), 1.6, 0.6)
        if pull <= 0.001:
            flat(frame, img(unlock_at(t - b0)))
            return frame
        background(frame, t, 0.8, under="home-still.png", under_a=pull)
        scr = img(rec_at("paging-page", t - at(1, 2), 2.05))
        phone(frame, scr, 360, mix(640, 700, pull), mix(1.0, 0.74, pull), mix(0, 13, pull), mix(0, -5, pull),
              mix(0, 1.5, pull), sweep=win(t, at(1, 2.4), at(1, 3.6)), shadow=0.55 * pull)
        v = spring(t - at(1, 2.5), 2.0, 0.5)
        put(frame, text((("Your phone", WHITE), (".", BLUE)), 84, 760, -0.02), 360, 110 + (1 - v) * 50,
            alpha=min(1, v * 1.5))
        darken_edges(frame, 0.4 * pull)
        return frame

    if t < b3:
        # ---- control centre, then a folder: real Go motion on tilted screens; "Your way."
        first = t < at(2, 2)
        t0 = b1 if first else at(2, 2)
        u = spring(t - t0, 1.9, 0.5)
        side = -1 if first else 1
        name = "cc-pull" if first else "folder-pop"
        scr = img(rec_at(name, t - t0, 1.55 if first else 1.05, skip=0))
        under = "cc-open.png" if first else "folder-open.png"
        background(frame, t, 0.8, under=under, under_a=1.0)
        out = ease_in(win(t, at(2, 3.25), b3))
        phone(frame, scr, 360 + side * (1 - u) * 260, 700 + out * 900, 0.74 * (1 + 0.04 * (1 - u)),
              side * mix(28, 9, u), -5 + out * 25, side * mix(4, 1, u), sweep=win(t, t0 + 0.15, t0 + 0.8), shadow=0.55)
        # the words: "Your phone." flies up, "Your way." comes in
        if first:
            v = 1.0
            o = ease_in(win(t, at(2, 1.6), at(2, 2)))
            put(frame, text((("Your phone", WHITE), (".", BLUE)), 84, 760, -0.02), 360, 110 - o * 120, alpha=1 - o)
        v = spring(t - at(2, 1.85), 2.0, 0.5)
        o = ease_in(win(t, at(2, 3.4), b3))
        put(frame, text((("Your way", WHITE), (".", BLUE)), 84, 760, -0.02), 360, 110 + (1 - v) * 70 - o * 140,
            alpha=min(1, v * 1.5) * (1 - o))
        darken_edges(frame, 0.45)
        return frame

    if t < b5:
        # ---- the games, a cut on every beat; "PLAY." huge behind them
        beat = (t - b3) / BEAT
        k = max(i for i, g in enumerate(GAMES) if g[0] <= beat + 1e-9)
        gb, glen, label = GAMES[k]
        t0 = b3 + gb * BEAT
        tau = t - t0
        name = game_screen(k, tau)
        u = spring(tau, 2.3, 0.45)
        side = 1 if k % 2 else -1
        background(frame, t, 0.9, under=name, under_a=1.0)
        # the word behind
        pv = spring(t - b3, 2.6, 0.42)
        pulse = 1 + 0.035 * math.exp(-tau * 9)
        drift = (t - b3) * 5
        put(frame, text((("PLAY", WHITE), (".", BLUE)), 196, 900, -0.03), 360 - drift, 190,
            scale=mix(1.9, 1.0, pv) * pulse, alpha=min(1, pv * 2))
        landscape = k in (0, 1)
        if landscape:
            turn = spring(t - b3, 1.7, 0.55)
            rollv = mix(0, -90, turn) if k == 0 else -90 + 3 * side * (1 - u)
            phone(frame, screen_of(name), 360, 720, mix(0.66, 0.52, turn) if k == 0 else 0.52,
                  side * mix(16, 5, u), mix(10, 6, u), rollv, sweep=win(tau, 0.1, 0.45), shadow=0.6)
        else:
            phone(frame, screen_of(name), 360 + side * (1 - u) * 40, 755 + (1 - u) * 60, 0.635 * mix(1.08, 1.0, u),
                  side * mix(22, 8, u), mix(10, 5, u), side * mix(3, 0.5, u), sweep=win(tau, 0.05, 0.4), shadow=0.6)
        lv = spring(tau, 2.4, 0.5)
        ly = 1010 if landscape else 1232
        if k == 0 or GAMES[k - 1][2] != label:
            put(frame, text(((label, WHITE),), 40, 620), 360, ly + (1 - lv) * 30, alpha=min(1, lv * 1.6) * 0.9)
        else:
            put(frame, text(((label, WHITE),), 40, 620), 360, ly, alpha=0.9)
        # a flash on the drop
        if t - b3 < 0.12:
            flash = Image.new("RGBA", (W, H), (255, 255, 255, int(110 * (1 - (t - b3) / 0.12))))
            frame.alpha_composite(flash)
        darken_edges(frame, 0.45)
        return frame

    if t < b6:
        # ---- camera, video, gallery, music: one word a beat
        words = [("Snap", "camera-photo.png"), ("Film", "camera-video.png"), ("Look back", "gallery-grid.png"),
                 ("Listen", "music-library.png")]
        k = min(3, int((t - b5) / BEAT))
        t0 = b5 + k * BEAT
        tau = t - t0
        word, name = words[k]
        u = spring(tau, 2.3, 0.45)
        side = -1 if k % 2 else 1
        background(frame, t, 0.9, under=name, under_a=1.0)
        enter = spring(t - b5, 1.8, 0.6)
        out = ease_in(win(t, at(5, 3.55), b6))
        phone(frame, img(name), 360 + side * (1 - u) * 50, 790 + (1 - enter) * 700 + out * 260, 0.66 * mix(1.06, 1.0, u) * (1 - 0.3 * out),
              side * mix(20, 7, u), mix(10, 5, u) + out * 20, side * mix(2.5, 0.5, u), sweep=win(tau, 0.05, 0.42),
              shadow=0.6, alpha=1 - out)
        delay = 0.05 if k else 0.0
        wv = spring(tau - delay, 2.4, 0.48)
        put(frame, text(((word, WHITE), (".", BLUE)), 130 if k != 2 else 112, 820, -0.03), 360, 205 + (1 - wv) * 70,
            scale=mix(1.12, 1.0, wv), alpha=min(1, wv * 1.8) * (1 - out))
        if k > 0 and tau < 0.08:         # the word before leaves upwards
            pw = words[k - 1][0]
            o = ease_in(tau / 0.08)
            put(frame, text(((pw, WHITE), (".", BLUE)), 130 if k != 3 else 112, 820, -0.03), 360, 205 - o * 110,
                scale=1 - 0.1 * o, alpha=1 - o)
        darken_edges(frame, 0.45)
        return frame

    # ---- "LiteKern Go 12", then "Made for you."
    background(frame, t, mix(1.1, 0.0, ease(win(t, at(7, 2.4), LENGTH - 0.2))))
    u = spring(t - b6, 0.9, 0.62)
    leave = ease_in(win(t, at(6, 3.35), b7 + 0.02))
    if leave < 1:
        phone(frame, img("home-still.png"), 360, mix(1900, 1010, u) + leave * 700, 0.50, mix(48, -16, u),
              mix(28, 10, u), mix(-6, 2, u), sweep=win(t, at(6, 1.2), at(6, 2.6)), shadow=0.55, focus=1.2)
        tv = spring(t - b6, 1.6, 0.5)
        put(frame, text((("LiteKern Go", WHITE),), 66, 720, -0.01), 360, 205 - leave * 120 + (1 - tv) * 40,
            alpha=min(1, tv * 1.5) * (1 - leave))
        nv = spring(t - at(6, 0.5), 1.5, 0.48)
        twelve = text((("12", BLUE),), 430, 700, -0.04)
        sw = win(t, at(6, 1.6), at(6, 3.0))
        if 0 < sw < 1:
            twelve = shine(twelve, sw)
        put(frame, twelve, 360, 470 - leave * 160, scale=mix(2.4, 1.0, nv) * (1 + 0.15 * leave),
            alpha=min(1, nv * 1.6) * (1 - leave), blur=max(0, (1 - nv) * 8))
    words = [("Made", 0.0), ("for", 0.5), ("you", 1.0)]
    fade = 1 - ease(win(t, at(7, 2.35), LENGTH - 0.3))
    f = font(104, 800)
    total = sum(f.getlength(w + " ") for w, _ in words) - f.getlength(" ") + f.getlength(".")
    x = 360 - total / 2
    for w, bt in words:
        v = spring(t - at(7, bt), 2.0, 0.5)
        timg = text(((w, WHITE), (".", BLUE)) if w == "you" else ((w, WHITE),), 104, 800, -0.02)
        put(frame, timg, x + timg.width / 2, 600 + (1 - v) * 70, alpha=min(1, v * 1.6) * fade)
        x += f.getlength(w + " ")
    bv = spring(t - at(7, 2.0), 1.6, 0.6)
    put(frame, text((("by your brother", GREY),), 44, 500, 0.01), 360, 715 + (1 - bv) * 25, alpha=min(1, bv * 1.4) * fade)
    return frame


def shine(timg, u):
    """A light sweep across type, inside its own letters."""
    a = timg.getchannel("A")
    band = Image.new("L", timg.size, 0)
    d = ImageDraw.Draw(band)
    cx = mix(-timg.width * 0.4, timg.width * 1.4, u)
    for k in range(-60, 61, 2):
        d.line([(cx + k - timg.height * 0.35, timg.height), (cx + k + timg.height * 0.35, 0)],
               fill=int(210 * math.exp(-(k / 34) ** 2)), width=3)
    band = ImageChops.multiply(band, a)
    out = timg.copy()
    out.paste((255, 255, 255, 255), (0, 0), band)
    out.putalpha(a)
    return out


def frame_at(job):
    i, fps, out, size = job
    t = i / fps
    im = render(t).convert("RGB")
    if size != (W, H):
        im = im.resize(size, Image.LANCZOS)
    im.save(os.path.join(out, "%05d.jpg" % i), quality=94)
    return i


def main():
    args = sys.argv[1:]
    out = os.path.abspath(args[0])
    fps, size, rng, jobs = 30, (W, H), None, max(1, (os.cpu_count() or 4) - 2)
    for k, a in enumerate(args):
        if a == "--fps":
            fps = int(args[k + 1])
        elif a == "--size":
            size = tuple(int(v) for v in args[k + 1].split("x"))
        elif a == "--frames":
            lo, hi = args[k + 1].split("-")
            rng = (int(lo), int(hi))
        elif a == "--jobs":
            jobs = int(args[k + 1])
    os.makedirs(out, exist_ok=True)
    n = int(round(LENGTH * fps))
    todo = list(range(*rng)) if rng else list(range(n))
    with ProcessPoolExecutor(jobs) as ex:
        for done, i in enumerate(ex.map(frame_at, [(i, fps, out, size) for i in todo], chunksize=4)):
            if done % 30 == 0:
                print("frame", i, flush=True)
    print("%d frames in %s" % (len(todo), out))


if __name__ == "__main__":
    main()

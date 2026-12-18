#!/usr/bin/env python3
# Demo things for the product film's screenshots (tools/film/shoot.py), all made here, nothing real:
#   tools/film/demo/pictures/  made-up landscapes for Gallery (no real photos)
#   tools/film/demo/music/     short original songs (synthesized) with album art, for Music
#   python tools/film/make_demo.py            (needs Pillow)
import math, os, random, struct, wave

from PIL import Image, ImageChops, ImageDraw, ImageFilter

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "demo")


def lerp(a, b, t):
    return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3))


def ridge(rng, w, rough, base, amp):
    """A mountain line: midpoint displacement, w+1 heights."""
    n = 1
    while n < w:
        n *= 2
    h = [0.0] * (n + 1)
    step, a = n, amp
    while step > 1:
        half = step // 2
        for i in range(half, n, step):
            h[i] = (h[i - half] + h[i + half]) / 2 + rng.uniform(-a, a)
        step, a = half, a * rough
    return [base + h[i * n // w] for i in range(w + 1)]


def landscape(seed, sky_top, sky_low, sun, layers, stars=False, water=False, W=1080, H=1440):
    rng = random.Random(seed)
    im = Image.new("RGB", (W, H))
    d = ImageDraw.Draw(im)
    horizon = int(H * 0.62)
    for y in range(H):
        d.line([(0, y), (W, y)], fill=lerp(sky_top, sky_low, min(1, y / horizon) ** 1.4))
    if stars:
        for _ in range(260):
            x, y = rng.randrange(W), rng.randrange(int(horizon * 0.8))
            v = rng.randrange(120, 255)
            d.point((x, y), fill=(v, v, v))
    if sun:
        sx, sy, sr, col = sun
        glow = Image.new("RGB", (W, H), (0, 0, 0))
        gd = ImageDraw.Draw(glow)
        gd.ellipse([sx - sr * 4, sy - sr * 4, sx + sr * 4, sy + sr * 4], fill=tuple(c // 3 for c in col))
        gd.ellipse([sx - sr * 2, sy - sr * 2, sx + sr * 2, sy + sr * 2], fill=tuple(c // 2 for c in col))
        glow = glow.filter(ImageFilter.GaussianBlur(sr * 1.5))
        im = ImageChops.add(im, glow)
        d = ImageDraw.Draw(im)
        d.ellipse([sx - sr, sy - sr, sx + sr, sy + sr], fill=col)
    for i, (col, base, amp, rough) in enumerate(layers):
        line = ridge(rng, W, rough, base * H, amp * H)
        poly = [(x, line[x]) for x in range(0, W + 1, 4)] + [(W, H), (0, H)]
        d.polygon(poly, fill=col)
    if water:
        top = int(H * 0.8)
        part = im.crop((0, top - (H - top), W, top)).transpose(Image.FLIP_TOP_BOTTOM)
        part = part.filter(ImageFilter.GaussianBlur(3))
        part = Image.blend(part, Image.new("RGB", part.size, water), 0.35)
        im.paste(part, (0, top))
        d = ImageDraw.Draw(im)
        for _ in range(140):
            y = rng.randrange(top, H)
            x = rng.randrange(W)
            d.line([(x, y), (x + rng.randrange(20, 90), y)], fill=lerp(water, (255, 255, 255), 0.25))
    return im.filter(ImageFilter.GaussianBlur(0.6))


def pictures():
    os.makedirs(os.path.join(OUT, "pictures"), exist_ok=True)
    scenes = [
        dict(seed=3, sky_top=(38, 52, 120), sky_low=(250, 150, 90), sun=(700, 820, 70, (255, 226, 170)),
             layers=[((120, 72, 110), .58, .10, .55), ((70, 40, 80), .66, .08, .5), ((28, 18, 40), .76, .06, .5)]),
        dict(seed=8, sky_top=(90, 160, 230), sky_low=(205, 230, 250), sun=None,
             layers=[((150, 175, 205), .50, .16, .55), ((90, 120, 150), .60, .10, .5), ((40, 70, 60), .74, .05, .6)],
             water=(60, 110, 150)),
        dict(seed=13, sky_top=(8, 10, 30), sky_low=(40, 50, 100), sun=(300, 300, 40, (235, 235, 220)), stars=True,
             layers=[((30, 36, 70), .62, .10, .55), ((15, 18, 40), .72, .06, .5)]),
        dict(seed=21, sky_top=(250, 120, 70), sky_low=(255, 210, 120), sun=(540, 780, 110, (255, 245, 200)),
             layers=[((200, 110, 60), .66, .05, .6), ((150, 70, 40), .74, .04, .5), ((90, 40, 30), .84, .03, .5)]),
        dict(seed=34, sky_top=(160, 190, 220), sky_low=(235, 240, 245), sun=None,
             layers=[((235, 240, 248), .48, .18, .55), ((190, 205, 225), .60, .12, .5), ((60, 90, 80), .76, .05, .6)]),
        dict(seed=55, sky_top=(60, 30, 90), sky_low=(230, 100, 120), sun=(400, 860, 60, (255, 200, 180)),
             layers=[((90, 40, 90), .64, .08, .55), ((40, 20, 50), .72, .05, .5)], water=(110, 50, 90)),
    ]
    for i, sc in enumerate(scenes):
        im = landscape(**sc)
        im.save(os.path.join(OUT, "pictures", "IMG-20261215-1%02d%02d.png" % (10 + i, 7 * i)))
        print("picture", i)
        if i == 0:      # the same scene as the PC's fake camera sees it (LKX_FAKE_CAMERA=cam.ppm, 1280x720 RAW order)
            w = 1280 * im.width // im.height
            cam = im.resize((w, 1280)).crop(((w - 720) // 2, 0, (w - 720) // 2 + 720, 1280)).transpose(Image.ROTATE_90)
            with open(os.path.join(OUT, "cam.ppm"), "wb") as f:
                f.write(b"P6 1280 720 255\n" + cam.tobytes())


# --- songs -------------------------------------------------------------------------------------------
RATE = 16000


def song(path, bpm, root, prog, seconds, seed):
    rng = random.Random(seed)
    n = int(RATE * seconds)
    out = [0.0] * n
    beat = 60 / bpm
    def add(t0, dur, f, amp, kind="sine", decay=6.0):
        a, b = int(t0 * RATE), min(n, int((t0 + dur) * RATE))
        ph = 0.0
        for i in range(a, b):
            t = (i - a) / RATE
            ph += f / RATE
            x = ph % 1.0
            v = math.sin(2 * math.pi * ph) if kind == "sine" else (4 * abs(x - .5) - 1) if kind == "tri" else (2 * x - 1)
            out[i] += v * amp * math.exp(-decay * t) * min(1, t * 200)
    t, k = 0.0, 0
    while t < seconds:
        chord = prog[k % len(prog)]
        for s in range(8):                                  # arpeggio, eighth notes
            note = root + chord[s % len(chord)] + 12 * (s // 4 % 2)
            add(t + s * beat / 2, beat, 440 * 2 ** ((note - 69) / 12), 0.16, "tri", 5)
        add(t, beat * 4, 440 * 2 ** ((root + chord[0] - 24 - 69) / 12), 0.30, "sine", 0.8)
        for s in range(4):
            add(t + s * beat, 0.2, 55, 0.5, "sine", 18)       # kick
        t, k = t + beat * 4, k + 1
    peak = max(1e-6, max(abs(v) for v in out))
    with wave.open(path, "wb") as w:
        w.setnchannels(1), w.setsampwidth(2), w.setframerate(RATE)
        w.writeframes(b"".join(struct.pack("<h", int(v / peak * 0.8 * 32767 * min(1, (n - i) / RATE))) for i, v in enumerate(out)))


def art(path, c1, c2, shape, seed):
    rng = random.Random(seed)
    S = 400
    im = Image.new("RGB", (S, S))
    d = ImageDraw.Draw(im)
    for y in range(S):
        d.line([(0, y), (S, y)], fill=lerp(c1, c2, y / S))
    lay = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    ld = ImageDraw.Draw(lay)
    if shape == "rings":
        for r in range(170, 20, -30):
            ld.ellipse([S / 2 - r, S / 2 - r, S / 2 + r, S / 2 + r], outline=(255, 255, 255, 90), width=6)
    elif shape == "sun":
        ld.ellipse([110, 90, 290, 270], fill=(255, 230, 190, 230))
        for i in range(6):
            ld.rectangle([0, 200 + i * 26, S, 210 + i * 26], fill=c2 + (255,))
    elif shape == "waves":
        for j in range(7):
            pts = [(x, 120 + j * 34 + 18 * math.sin(x / 40 + j)) for x in range(0, S + 1, 8)]
            ld.line(pts, fill=(255, 255, 255, 120), width=5)
    elif shape == "grid":
        for j in range(10):
            ld.line([(S / 2, 150), (j * S / 9, S)], fill=(255, 255, 255, 110), width=3)
            ld.line([(0, 200 + j * j * 2.2), (S, 200 + j * j * 2.2)], fill=(255, 255, 255, 110), width=3)
        ld.ellipse([140, 40, 260, 160], fill=(255, 120, 180, 220))
    else:
        for _ in range(26):
            x, y, r = rng.randrange(S), rng.randrange(S), rng.randrange(8, 50)
            ld.ellipse([x - r, y - r, x + r, y + r], fill=(255, 255, 255, rng.randrange(40, 120)))
    im = Image.alpha_composite(im.convert("RGBA"), lay.filter(ImageFilter.GaussianBlur(1))).convert("RGB")
    im.save(path)


def music():
    d = os.path.join(OUT, "music")
    os.makedirs(d, exist_ok=True)
    songs = [
        ("Night Drive", 112, 57, [[0, 3, 7], [-4, 0, 3], [-2, 2, 5], [-5, -1, 2]], (40, 30, 110), (230, 80, 160), "grid"),
        ("Lift Off", 128, 60, [[0, 4, 7], [-3, 0, 4], [-7, -3, 0], [-5, -1, 2]], (20, 90, 200), (120, 220, 255), "rings"),
        ("Golden Hour", 96, 62, [[0, 4, 7, 11], [-3, 0, 4, 7], [5, 9, 12], [-5, -1, 2, 5]], (250, 140, 60), (120, 40, 80), "sun"),
        ("Low Tide", 84, 55, [[0, 3, 7, 10], [-2, 2, 5], [-4, 0, 3, 7], [-5, -2, 2]], (10, 60, 90), (40, 170, 170), "waves"),
        ("Pixel Party", 140, 64, [[0, 4, 7], [5, 9, 12], [-3, 0, 4], [-5, -1, 2]], (120, 40, 200), (40, 200, 150), "dots"),
    ]
    for i, (name, bpm, root, prog, c1, c2, shape) in enumerate(songs):
        song(os.path.join(d, name + ".wav"), bpm, root, prog, 34 + 7 * i, i)
        art(os.path.join(d, name + ".png"), c1, c2, shape, i)
        print("song", name)


if __name__ == "__main__":
    pictures()
    music()

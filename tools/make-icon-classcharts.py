"""The Class Charts shortcut's icon, our own drawing (not the company's logo): a violet tile with three
rising bars and a star over the tallest, drawn 4x and scaled down.
Usage: PYTHONPATH=~/pil/root/usr/lib/python3/dist-packages LD_LIBRARY_PATH=~/pil/root/usr/lib/x86_64-linux-gnu python3 tools/make-icon-classcharts.py
Writes assets/icons/source/classcharts-1024.png and assets/icons/classcharts.png (112)."""
import math

from PIL import Image, ImageDraw

K = 4
S = 1024 * K
im = Image.new("RGBA", (S, S), (0, 0, 0, 0))
d = ImageDraw.Draw(im)


def p(v):
    return v * K


def box(x1, y1, x2, y2, r, colour):
    d.rounded_rectangle((p(x1), p(y1), p(x2), p(y2)), radius=p(r), fill=colour)


box(96, 96, 928, 928, 190, (97, 53, 131, 255))
white = (246, 245, 252, 255)
box(240, 590, 368, 784, 36, white)
box(448, 480, 576, 784, 36, white)
box(656, 400, 784, 784, 36, white)
star = []
for i in range(10):
    a = math.radians(-90 + i * 36)
    r = 118 if i % 2 == 0 else 52
    star.append((p(720 + r * math.cos(a)), p(264 + r * math.sin(a))))
d.polygon(star, fill=(248, 197, 55, 255))
big = im.resize((1024, 1024), Image.LANCZOS)
big.save("assets/icons/source/classcharts-1024.png")
big.resize((112, 112), Image.LANCZOS).save("assets/icons/classcharts.png")

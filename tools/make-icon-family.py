"""The Family app's icon: a dark tile with a ring that is part full (screen time used) round a heart,
drawn 4x and scaled down.
Usage: PYTHONPATH=~/pil/root/usr/lib/python3/dist-packages LD_LIBRARY_PATH=~/pil/root/usr/lib/x86_64-linux-gnu python3 tools/make-icon-family.py
Writes assets/icons/source/family-1024.png and assets/icons/family.png (112)."""
from PIL import Image, ImageDraw

K = 4
S = 1024 * K
im = Image.new("RGBA", (S, S), (0, 0, 0, 0))
d = ImageDraw.Draw(im)


def p(v):
    return v * K


d.rounded_rectangle((p(96), p(96), S - p(96), S - p(96)), radius=p(190), fill=(36, 40, 52, 255))
cx = cy = p(512)
r = p(300)
box = (cx - r, cy - r, cx + r, cy + r)
d.arc(box, 0, 360, fill=(70, 76, 94, 255), width=p(64))
d.arc(box, -90, 160, fill=(46, 194, 126, 255), width=p(64))
# round ends of the green arc
import math
for deg in (-90, 160):
    a = math.radians(deg)
    x = cx + r * math.cos(a)
    y = cy + r * math.sin(a)
    d.ellipse((x - p(32), y - p(32), x + p(32), y + p(32)), fill=(46, 194, 126, 255))
# the heart: two circles and a triangle
hc = (230, 97, 0, 255)
d.ellipse((p(398), p(400), p(518), p(520)), fill=hc)
d.ellipse((p(506), p(400), p(626), p(520)), fill=hc)
d.polygon([(p(404), p(484)), (p(620), p(484)), (p(512), p(636))], fill=hc)
big = im.resize((1024, 1024), Image.LANCZOS)
big.save("assets/icons/source/family-1024.png")
big.resize((112, 112), Image.LANCZOS).save("assets/icons/family.png")

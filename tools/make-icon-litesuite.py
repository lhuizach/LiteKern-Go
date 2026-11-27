#!/usr/bin/env python3
"""LiteSuite's app icon: a page with lines of writing and a turned-down corner, on blue.
Needs Pillow only.

    python3 tools/make-icon-litesuite.py     # assets/icons/litesuite.png (and its 1024 px source)
"""
import os

from PIL import Image, ImageDraw

N = 1024
HERE = os.path.dirname(os.path.abspath(__file__))
ICONS = os.path.join(HERE, "..", "assets", "icons")


def draw():
    # the tile: a blue that goes darker downwards
    top, bottom = (74, 144, 232), (38, 82, 170)
    grad = Image.new("RGBA", (N, N))
    d = ImageDraw.Draw(grad)
    for y in range(N):
        d.line([(0, y), (N, y)], fill=tuple(a + (b - a) * y // N for a, b in zip(top, bottom)) + (255,))
    tile = Image.new("L", (N, N), 0)
    ImageDraw.Draw(tile).rounded_rectangle([87, 87, N - 88, N - 88], radius=210, fill=255)
    icon = Image.new("RGBA", (N, N), (0, 0, 0, 0))
    icon.paste(grad, (0, 0), tile)

    d = ImageDraw.Draw(icon)
    x0, y0, x1, y1, fold = 300, 236, 724, 792, 128
    d.polygon([(x0, y0), (x1 - fold, y0), (x1, y0 + fold), (x1, y1), (x0, y1)], fill=(248, 249, 252, 255))
    d.polygon([(x1 - fold, y0), (x1, y0 + fold), (x1 - fold, y0 + fold)], fill=(170, 196, 235, 255))
    # writing: a heading, then lines
    d.rounded_rectangle([x0 + 60, y0 + 90, x0 + 220, y0 + 146], radius=28, fill=(38, 82, 170, 255))
    for i, right in enumerate((364, 364, 300, 364, 236)):
        y = y0 + 220 + i * 62
        d.rounded_rectangle([x0 + 60, y, x0 + right, y + 30], radius=15, fill=(120, 140, 170, 255))
    return icon


def main():
    big = draw()
    os.makedirs(os.path.join(ICONS, "source"), exist_ok=True)
    big.save(os.path.join(ICONS, "source", "litesuite-1024.png"), optimize=True)
    big.resize((112, 112), Image.LANCZOS).save(os.path.join(ICONS, "litesuite.png"), optimize=True)
    print("assets/icons/litesuite.png")


if __name__ == "__main__":
    main()

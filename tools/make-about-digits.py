#!/usr/bin/env python3
# LiteKern Go: the About page's big version number. Cuts the digits of LKX_GO_VERSION out of the
# bold 320 px clock font (assets/fonts/clock-hd-bold.png and .json) into apps/settings/bigdigits.h.
# Run after changing the version's digits: python3 tools/make-about-digits.py 12
import json, os, struct, sys, zlib

os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
text = sys.argv[1] if len(sys.argv) > 1 else "12"
data = open("assets/fonts/clock-hd-bold.png", "rb").read()
pos, idat = 8, b""
while pos < len(data):
    n, kind = struct.unpack(">I4s", data[pos:pos + 8])
    if kind == b"IHDR":
        w, h, depth, colour = struct.unpack(">IIBB", data[pos + 8:pos + 18])
        assert depth == 8 and colour == 0
    elif kind == b"IDAT":
        idat += data[pos + 8:pos + 8 + n]
    pos += 12 + n
raw = zlib.decompress(idat)
rows, prev = [], bytearray(w)
for y in range(h):
    f, line = raw[y * (w + 1)], bytearray(raw[y * (w + 1) + 1:(y + 1) * (w + 1)])
    for x in range(w):
        a = line[x - 1] if x else 0
        b, c = prev[x], prev[x - 1] if x else 0
        if f == 1:
            line[x] = (line[x] + a) & 255
        elif f == 2:
            line[x] = (line[x] + b) & 255
        elif f == 3:
            line[x] = (line[x] + (a + b) // 2) & 255
        elif f == 4:
            p = a + b - c
            pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
            line[x] = (line[x] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
    rows.append(line)
    prev = line
glyphs = {g["c"]: g for g in json.load(open("assets/fonts/clock-hd-bold.json"))["faces"][0]["glyphs"]}
used = [glyphs[ord(ch)] for ch in text]
top = min(g["yoff"] for g in used)
out = ["/* Made by tools/make-about-digits.py from the Ubuntu Sans bold clock font: don't edit. */",
       "struct bigdigit {", "    int w, h, dy, adv;", "    const unsigned char *cov;", "};"]
for i, g in enumerate(used):
    cov = [v for y in range(g["h"]) for v in rows[g["y"] + y][g["x"]:g["x"] + g["w"]]]
    out.append("static const unsigned char bigdigit_cov%d[] = {" % i)
    out += ["    " + ",".join(map(str, cov[k:k + 32])) + "," for k in range(0, len(cov), 32)]
    out.append("};")
out.append("static const struct bigdigit bigdigits[] = {")
for i, g in enumerate(used):
    out.append("    { %d, %d, %d, %d, bigdigit_cov%d }," % (g["w"], g["h"], g["yoff"] - top, (g["adv64"] + 32) // 64, i))
out.append("};")
out.append("#define BIGDIGITS %d" % len(used))
out.append("#define BIGDIGITS_H %d" % max(g["yoff"] - top + g["h"] for g in used))
open("apps/settings/bigdigits.h", "w", newline="\n").write("\n".join(out) + "\n")
print("apps/settings/bigdigits.h:", text)

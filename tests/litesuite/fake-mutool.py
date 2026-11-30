#!/usr/bin/env python3
# Stands in for MuPDF's mutool in LiteSuite's PDF tests (LKX_PDF_TOOL): the same two commands, with made-up
# answers. A "PDF" here is "%PDF-" and then words: pages=N sets the page count, BROKEN fails to open,
# bad=N fails to draw page N. Each page drawn is a coloured sheet with N black bars, to tell pages apart.
import re
import sys

args = sys.argv[1:]


def info(path):
    data = open(path, "rb").read()
    if b"BROKEN" in data:
        sys.exit(1)
    pages = re.search(rb"pages=(\d+)", data)
    return data, int(pages.group(1)) if pages else 3


if args[0] == "show":
    print(info(args[1])[1])
else:
    opt = {}
    i = 1
    while args[i].startswith("-"):
        if args[i] == "-q":
            i += 1
        else:
            opt[args[i]] = args[i + 1]
            i += 2
    path, page = args[i], int(args[i + 1])
    data, pages = info(path)
    if page > pages or b"bad=%d " % page in data:
        sys.exit(1)
    w = int(opt["-w"])
    h = min(int(opt["-h"]), w * 842 // 595)
    paper = bytes([(250, 250, 250), (255, 244, 214), (222, 238, 255)][(page - 1) % 3])
    plain = paper * w
    barred = paper * (w // 10) + b"\0\0\0" * (w * 8 // 10)
    barred += paper * (w - len(barred) // 3)
    unit = max(1, w // 24)
    with open(opt["-o"], "wb") as out:
        out.write(b"P6\n%d %d\n255\n" % (w, h))
        for y in range(h):
            k = y // unit
            out.write(barred if 2 <= k < 2 + 2 * page and k % 2 == 0 else plain)

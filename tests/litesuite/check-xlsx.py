#!/usr/bin/env python3
"""A second opinion on the spreadsheets sheet_test saved, from readers that
aren't ours: Python's zip and XML, and the rules Excel's file format sets for
cells, rows and shared formulas. It is not Excel: opening one there is still the
real check.

Usage: check-xlsx.py DIR"""
import glob
import re
import sys
import xml.etree.ElementTree as ET
import zipfile

M = "{http://schemas.openxmlformats.org/spreadsheetml/2006/main}"
CELL = ["f", "v", "is", "extLst"]


def col_of(ref):
    letters = re.match(r"[A-Z]+", ref).group(0)
    n = 0
    for c in letters:
        n = n * 26 + ord(c) - 64
    return n


def check(path):
    wrong = []
    with zipfile.ZipFile(path) as z:
        if z.testzip():
            return ["a bad CRC"]
        names = set(z.namelist())
        roots = {}
        for name in names:
            if name.endswith(".xml") or name.endswith(".rels"):
                try:
                    roots[name] = ET.fromstring(z.read(name))
                except ET.ParseError as e:
                    wrong.append("%s: %s" % (name, e))
        if wrong:
            return wrong
        for over in roots["[Content_Types].xml"]:
            part = over.get("PartName")
            if part and part.lstrip("/") not in names:
                wrong.append("a content type for %s, which isn't there" % part)
        for name, root in roots.items():
            if name.endswith(".rels"):
                base = name.replace("_rels/", "").replace(".rels", "")
                folder = base.rsplit("/", 1)[0] + "/" if "/" in base else ""
                for rel in root:
                    to = rel.get("Target")
                    full = to.lstrip("/") if to.startswith("/") else folder + to
                    if rel.get("TargetMode") != "External" and full not in names:
                        wrong.append("%s points at %s, which isn't there" % (name, full))
        xfs = roots["xl/styles.xml"].find(M + "cellXfs") if "xl/styles.xml" in roots else None
        nstyles = len(xfs) if xfs is not None else 1
        if xfs is not None and xfs.get("count") not in (None, str(len(xfs))):
            wrong.append("cellXfs counts %s, holds %d" % (xfs.get("count"), len(xfs)))
        for name, root in roots.items():
            if not name.startswith("xl/worksheets/") or not name.endswith(".xml"):
                continue
            data = root.find(M + "sheetData")
            if data is None:
                wrong.append("%s: no sheetData" % name)
                continue
            last_row = 0
            masters, uses = set(), set()
            for row in data.findall(M + "row"):
                r = int(row.get("r", last_row + 1))
                if r <= last_row:
                    wrong.append("%s: row %d after %d" % (name, r, last_row))
                last_row = r
                last_col = 0
                for c in row.findall(M + "c"):
                    ref = c.get("r")
                    if ref is None:
                        last_col += 1
                        continue
                    if int(re.sub(r"[A-Z]+", "", ref)) != r:
                        wrong.append("%s: %s in row %d" % (name, ref, r))
                    if col_of(ref) <= last_col:
                        wrong.append("%s: %s out of order" % (name, ref))
                    last_col = col_of(ref)
                    if int(c.get("s", 0)) >= nstyles:
                        wrong.append("%s: %s has a format that isn't there" % (name, ref))
                    kids = [k.tag[len(M):] for k in c]
                    if [k for k in CELL if k in kids] != kids:
                        wrong.append("%s: %s holds %s" % (name, ref, kids))
                    if c.get("t") == "inlineStr" and c.find(M + "is") is None:
                        wrong.append("%s: %s says inlineStr and has none" % (name, ref))
                    f = c.find(M + "f")
                    if f is not None and f.get("t") == "shared":
                        if f.text:
                            masters.add(f.get("si"))
                        else:
                            uses.add(f.get("si"))
            if uses - masters:
                wrong.append("%s: shared formulas %s have no first cell" % (name, uses - masters))
    return wrong


def main():
    paths = sorted(glob.glob(sys.argv[1] + "/*.xlsx"))
    bad = 0
    for p in paths:
        for w in check(p):
            print("FAIL  %s: %s" % (p, w))
            bad += 1
    print("second reader: %d saved spreadsheets, %d problems" % (len(paths), bad))
    sys.exit(1 if bad or not paths else 0)


main()

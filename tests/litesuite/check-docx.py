#!/usr/bin/env python3
"""A second opinion on the documents edit_test saved, from readers that aren't
ours: Python's zip and XML, and the order Word's file format wants. It is not
Word: opening one there is still the real check.

Usage: check-docx.py DIR"""
import glob
import sys
import xml.etree.ElementTree as ET
import zipfile

W = "{http://schemas.openxmlformats.org/wordprocessingml/2006/main}"
RPR = ("rStyle rFonts b bCs i iCs caps smallCaps strike dstrike outline shadow emboss imprint noProof snapToGrid "
       "vanish webHidden color spacing w kern position sz szCs highlight u effect bdr shd fitText vertAlign rtl cs em "
       "lang eastAsianLayout specVanish oMath rPrChange").split()
PPR = ("pStyle keepNext keepLines pageBreakBefore framePr widowControl numPr suppressLineNumbers pBdr shd tabs "
       "suppressAutoHyphens kinsoku wordWrap overflowPunct topLinePunct autoSpaceDE autoSpaceDN bidi adjustRightInd "
       "snapToGrid spacing ind contextualSpacing mirrorIndents suppressOverlap jc textDirection textAlignment "
       "textboxTightWrap outlineLvl divId cnfStyle rPr sectPr pPrChange").split()


def in_order(el, order):
    seen = [order.index(c.tag[len(W):]) for c in el if c.tag.startswith(W) and c.tag[len(W):] in order]
    return seen == sorted(seen) and len(seen) == len(set(seen))


def problems(path):
    found = []
    with zipfile.ZipFile(path) as z:
        if z.testzip():
            return ["a damaged zip entry"]
        names = set(z.namelist())
        trees = {}
        for n in names:
            if n.endswith(".xml") or n.endswith(".rels"):
                try:
                    trees[n] = ET.fromstring(z.read(n))
                except ET.ParseError as e:
                    found.append(f"{n}: {e}")
    doc = trees.get("word/document.xml")
    if doc is None:
        return found + ["no document"]
    for p in doc.iter(W + "p"):
        kids = [c.tag for c in p]
        if W + "pPr" in kids and kids.index(W + "pPr") != 0:
            found.append("pPr isn't first in a paragraph")
    for cell in doc.iter(W + "tc"):
        if cell.find(W + "p") is None and cell.find(W + "sdt") is None:
            found.append("a cell without a paragraph")
    for r in doc.iter(W + "r"):
        kids = [c.tag for c in r]
        if W + "rPr" in kids and kids.index(W + "rPr") != 0:
            found.append("rPr isn't first in a run")
    for tree in (doc, trees.get("word/styles.xml")):
        if tree is None:
            continue
        for el in tree.iter(W + "rPr"):
            if not in_order(el, RPR):
                found.append("run settings out of order")
        for el in tree.iter(W + "pPr"):
            if not in_order(el, PPR):
                found.append("paragraph settings out of order")
    used = {e.get(W + "val") for e in doc.iter(W + "numId")} - {"0", None}
    numbering = trees.get("word/numbering.xml")
    if used:
        if numbering is None:
            found.append("lists, but no numbering part")
        else:
            nums = {e.get(W + "numId") for e in numbering.findall(W + "num")}
            if used - nums:
                found.append(f"lists that aren't defined: {sorted(used - nums)}")
            tags = [c.tag for c in numbering]
            if W + "num" in tags and W + "abstractNum" in tags[tags.index(W + "num"):]:
                found.append("an abstractNum after a num")
    styles = trees.get("word/styles.xml")
    if styles is not None:
        ids = [s.get(W + "styleId") for s in styles.findall(W + "style")]
        if len(ids) != len(set(ids)):
            found.append("two styles with one id")
    return sorted(set(found))


bad = 0
files = sorted(glob.glob(sys.argv[1] + "/*.docx"))
for f in files:
    for what in problems(f):
        print(f"FAIL: {f.rsplit('/', 1)[-1]}: {what}")
        bad += 1
print(f"second reader: {len(files)} saved documents, {bad} problems")
sys.exit(1 if bad or not files else 0)

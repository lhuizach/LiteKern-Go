#!/usr/bin/env python3
"""Sample spreadsheets for LiteSuite's tests, written by hand with Python's zip
(no Excel involved):

  homework.xlsx  one of everything LiteSuite handles, in French and English
  prefixed.xlsx  the same sheet with "x:" before every element
  implicit.xlsx  rows and cells that don't say where they are
  broken.xlsx    homework.xlsx cut in half

Usage: make-xlsx.py DIR"""
import os
import sys
import zipfile

MAIN = "http://schemas.openxmlformats.org/spreadsheetml/2006/main"
R = "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
PKG = "http://schemas.openxmlformats.org/package/2006/relationships"
HEAD = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'

SHARED = [
    "Matière", "Note", "Coefficient", "Total", "Maths", "Français", "Anglais",
    None,                       # rich text
    "Moyenne", "Œuvre & <co> « été » 12 €", "Notes du trimestre",
]


def shared_xml():
    out = []
    for s in SHARED:
        if s is None:
            out.append('<si><r><rPr><b/></rPr><t>His</t></r><r><t xml:space="preserve">toire </t></r>'
                       '<rPh sb="0" eb="1"><t>nope</t></rPh></si>')
        else:
            out.append("<si><t>%s</t></si>" % s.replace("&", "&amp;").replace("<", "&lt;"))
    return HEAD + '<sst xmlns="%s" count="%d" uniqueCount="%d">%s</sst>' % (MAIN, len(out), len(out), "".join(out))


# 0 plain, 1 bold on grey, 2 percent, 3 date, 4 two decimals, 5 euros, 6 centred red
STYLES = HEAD + (
    '<styleSheet xmlns="%s">'
    '<numFmts count="1"><numFmt numFmtId="164" formatCode="#,##0.00\\ &quot;€&quot;;[Red]\\-#,##0.00\\ &quot;€&quot;"/></numFmts>'
    '<fonts count="3"><font><sz val="11"/><name val="Calibri"/></font><font><b/><sz val="11"/></font>'
    '<font><sz val="11"/><color rgb="FFC00000"/></font></fonts>'
    '<fills count="3"><fill><patternFill patternType="none"/></fill><fill><patternFill patternType="gray125"/></fill>'
    '<fill><patternFill patternType="solid"><fgColor rgb="FFD9D9D9"/></patternFill></fill></fills>'
    '<borders count="1"><border/></borders>'
    '<cellStyleXfs count="1"><xf numFmtId="0" fontId="0" fillId="0" borderId="0"/></cellStyleXfs>'
    '<cellXfs count="7">'
    '<xf numFmtId="0" fontId="0" fillId="0" borderId="0" xfId="0"/>'
    '<xf numFmtId="0" fontId="1" fillId="2" borderId="0" xfId="0" applyFont="1" applyFill="1"/>'
    '<xf numFmtId="9" fontId="0" fillId="0" borderId="0" xfId="0" applyNumberFormat="1"/>'
    '<xf numFmtId="14" fontId="0" fillId="0" borderId="0" xfId="0" applyNumberFormat="1"/>'
    '<xf numFmtId="2" fontId="0" fillId="0" borderId="0" xfId="0" applyNumberFormat="1"/>'
    '<xf numFmtId="164" fontId="0" fillId="0" borderId="0" xfId="0" applyNumberFormat="1"/>'
    '<xf numFmtId="0" fontId="2" fillId="0" borderId="0" xfId="0"><alignment horizontal="center"/></xf>'
    '</cellXfs></styleSheet>') % MAIN


def s(ref, i, style=0):
    return '<c r="%s"%s t="s"><v>%d</v></c>' % (ref, ' s="%d"' % style if style else "", i)


def n(ref, v, style=0):
    return '<c r="%s"%s><v>%s</v></c>' % (ref, ' s="%d"' % style if style else "", v)


def f(ref, formula, v, style=0, extra="", t=""):
    value = "" if v is None else "<v>%s</v>" % v
    return '<c r="%s"%s%s><f%s>%s</f>%s</c>' % (
        ref, ' s="%d"' % style if style else "", ' t="%s"' % t if t else "", extra, formula, value)


def row(r, cells, extra=""):
    return '<row r="%d"%s>%s</row>' % (r, extra, "".join(cells))


SHEET1_ROWS = [
    row(1, [s("A1", 0, 1), s("B1", 1, 1), s("C1", 2, 1), s("D1", 3, 1)], ' spans="1:4" ht="20" customHeight="1"'),
    row(2, [s("A2", 4), n("B2", 15), n("C2", 4), f("D2", "B2*C2", 60, extra=' t="shared" ref="D2:D4" si="0"')]),
    row(3, [s("A3", 5), n("B3", 12.5), n("C3", 3), f("D3", "", 37.5, extra=' t="shared" si="0"')]),
    row(4, [s("A4", 6), n("B4", 18), n("C4", 2), f("D4", "", 36, extra=' t="shared" si="0"')]),
    row(5, [s("A5", 7), n("C5", 1)]),
    row(6, [s("A6", 8, 1), f("B6", "SUM(D2:D4)/SUM(C2:C4)", "14.833333333333334", 4), f("C6", "SUM(C2:C5)", 10)]),
    row(8, [s("A8", 9), n("B8", "0.75", 2), n("C8", 46353, 3), n("D8", "-1234.5", 5)]),
    row(9, [  # things LiteSuite leaves alone
        f("A9", "VLOOKUP(&quot;Maths&quot;,A2:B4,2,FALSE)", 15),
        f("B9", "A9*2", 30),
        f("C9", "B2:B4*2", 30, extra=' t="array" ref="C9:C11"'),
        f("D9", "'Notes 2'!A1+1", 101)]),
    row(10, [n("C10", 25), '<c r="D10" t="b"><v>1</v></c>']),
    row(11, [n("C11", 36), '<c r="D11" t="e"><f>1/0</f><v>#DIV/0!</v></c>']),
    row(12, ['<c r="A12" t="inlineStr" s="6"><is><t>au centre</t></is></c>', f("B12", "B2+1", None),
             f("C12", "A2&amp;&quot; : &quot;&amp;B2", "Maths : 15", t="str"), '<c r="D12" s="1"/>']),
    row(13, ['<c r="A13" t="str"><v>a_x000A_b _x005F_x0041_</v></c>']),
]


def sheet1(rows):
    return HEAD + (
        '<worksheet xmlns="%s" xmlns:r="%s"><dimension ref="A1:D13"/>'
        '<sheetViews><sheetView workbookViewId="0"/></sheetViews><sheetFormatPr defaultRowHeight="15"/>'
        '<cols><col min="1" max="1" width="22.7" customWidth="1"/><col min="5" max="5" width="9" hidden="1"/></cols>'
        '<sheetData>%s</sheetData><mergeCells count="1"><mergeCell ref="A14:C14"/></mergeCells>'
        '<pageMargins left="0.7" right="0.7" top="0.75" bottom="0.75" header="0.3" footer="0.3"/></worksheet>'
    ) % (MAIN, R, "".join(rows))


SHEET2 = HEAD + (
    '<worksheet xmlns="%s" xmlns:r="%s"><sheetData>%s%s</sheetData><drawing r:id="rId1"/></worksheet>'
) % (MAIN, R, row(1, [n("A1", 100), s("B1", 10)]),
     row(2, [f("A2", "Sheet1!B6*2", "29.666666666666668"), f("B2", "AVERAGE(Sheet1!B:B)", "9.9")]))

CHAIN = HEAD + '<calcChain xmlns="%s"><c r="D2" i="1"/><c r="B6" i="1"/></calcChain>' % MAIN


def workbook():
    return HEAD + (
        '<workbook xmlns="%s" xmlns:r="%s"><workbookPr/><bookViews><workbookView activeTab="0"/></bookViews>'
        '<sheets><sheet name="Sheet1" sheetId="1" r:id="rId1"/><sheet name="Notes 2" sheetId="2" r:id="rId2"/></sheets>'
        '<calcPr calcId="191029"/></workbook>') % (MAIN, R)


def rels(items):
    return HEAD + '<Relationships xmlns="%s">%s</Relationships>' % (PKG, "".join(
        '<Relationship Id="rId%d" Type="%s/%s" Target="%s"/>' % (i + 1, R, t, to) for i, (t, to) in enumerate(items)))


def types():
    over = [("/xl/workbook.xml", "sheet.main"), ("/xl/worksheets/sheet1.xml", "worksheet"),
            ("/xl/worksheets/sheet2.xml", "worksheet"), ("/xl/styles.xml", "styles"),
            ("/xl/sharedStrings.xml", "sharedStrings"), ("/xl/calcChain.xml", "calcChain")]
    return HEAD + (
        '<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">'
        '<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>'
        '<Default Extension="xml" ContentType="application/xml"/>%s</Types>') % "".join(
        '<Override PartName="%s" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.%s+xml"/>' % o
        for o in over)


def save(path, first_sheet):
    parts = [
        ("[Content_Types].xml", types()),
        ("_rels/.rels", rels([("officeDocument", "xl/workbook.xml")])),
        ("xl/workbook.xml", workbook()),
        ("xl/_rels/workbook.xml.rels", rels([
            ("worksheet", "worksheets/sheet1.xml"), ("worksheet", "/xl/worksheets/sheet2.xml"),
            ("styles", "styles.xml"), ("sharedStrings", "sharedStrings.xml"), ("calcChain", "calcChain.xml")])),
        ("xl/worksheets/sheet1.xml", first_sheet),
        ("xl/worksheets/sheet2.xml", SHEET2),
        ("xl/styles.xml", STYLES),
        ("xl/sharedStrings.xml", shared_xml()),
        ("xl/calcChain.xml", CHAIN),
    ]
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        for name, text in parts:
            z.writestr(name, text)
        z.writestr("xl/media/untouched.bin", bytes(range(256)) * 4)


def prefixed(text):
    import re
    body = text[len(HEAD):]
    body = re.sub(r"<(/?)([A-Za-z])", r"<\1x:\2", body)
    return HEAD + body.replace('xmlns="%s"' % MAIN, 'xmlns:x="%s"' % MAIN)


IMPLICIT = HEAD + (
    '<worksheet xmlns="%s"><sheetData>'
    '<row><c><v>1</v></c><c><v>2</v></c><c><f>A1+B1</f><v>3</v></c></row>'
    '<row r="4"><c r="B4"><v>4</v></c><c><v>5</v></c></row>'
    '<row><c t="inlineStr"><is><t>five</t></is></c></row>'
    '</sheetData></worksheet>') % MAIN


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    at = lambda name: os.path.join(out, name)
    save(at("homework.xlsx"), sheet1(SHEET1_ROWS))
    save(at("prefixed.xlsx"), prefixed(sheet1(SHEET1_ROWS)))
    save(at("implicit.xlsx"), IMPLICIT)
    whole = open(at("homework.xlsx"), "rb").read()
    open(at("broken.xlsx"), "wb").write(whole[:len(whole) // 2])


main()

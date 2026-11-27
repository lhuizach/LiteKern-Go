#!/usr/bin/env python3
"""Sample Word documents for LiteSuite's tests, written the way Word writes them
(standard library only). They are not made by Word itself.

Usage: make-docx.py OUT_DIR
  homework.docx  one of everything LiteSuite handles, in French and English
  long.docx      3000 paragraphs
  broken.docx    homework.docx cut in half
  badxml.docx    a good zip with a damaged document inside
  deep.docx      tables and text boxes nested far too deep
  plain.docx     text and nothing else: no styles, no lists
  old.docx       the first bytes of an old (or password-locked) Word file
"""
import os
import struct
import sys
import zipfile
import zlib

NS = ('xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main" '
      'xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships" '
      'xmlns:wp="http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing" '
      'xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main" '
      'xmlns:c="http://schemas.openxmlformats.org/drawingml/2006/chart" '
      'xmlns:mc="http://schemas.openxmlformats.org/markup-compatibility/2006"')
HEAD = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'


def esc(s):
    return s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


def run(text, props=""):
    return f'<w:r>{"<w:rPr>" + props + "</w:rPr>" if props else ""}<w:t xml:space="preserve">{esc(text)}</w:t></w:r>'


def para(inner, props=""):
    return f'<w:p>{"<w:pPr>" + props + "</w:pPr>" if props else ""}{inner}</w:p>'


def style(name):
    return f'<w:pStyle w:val="{name}"/>'


def item(num, level, text):
    return para(run(text), style("ListParagraph") + f'<w:numPr><w:ilvl w:val="{level}"/><w:numId w:val="{num}"/></w:numPr>')


def cell(text, extra="", props=""):
    return f'<w:tc><w:tcPr>{extra}</w:tcPr>{para(run(text, props), "<w:spacing w:after=\"0\"/>")}</w:tc>'


def picture(rel, cx, cy):
    return (f'<w:r><w:drawing><wp:inline><wp:extent cx="{cx}" cy="{cy}"/><a:graphic><a:graphicData>'
            f'<a:blip r:embed="{rel}"/></a:graphicData></a:graphic></wp:inline></w:drawing></w:r>')


def png(w, h):
    rows = bytearray()
    for y in range(h):
        rows.append(0)
        for x in range(w):
            rows += bytes((40 + x * 200 // w, 90 + y * 150 // h, 200 if (x // 20 + y // 20) % 2 else 120))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(bytes(rows))) + chunk(b"IEND", b""))


STYLES = HEAD + f'''<w:styles {NS}>
<w:docDefaults><w:rPrDefault><w:rPr><w:sz w:val="22"/></w:rPr></w:rPrDefault>
<w:pPrDefault><w:pPr><w:spacing w:after="160" w:line="259" w:lineRule="auto"/></w:pPr></w:pPrDefault></w:docDefaults>
<w:style w:type="paragraph" w:default="1" w:styleId="Normal"><w:name w:val="Normal"/></w:style>
<w:style w:type="paragraph" w:styleId="Title"><w:name w:val="Title"/><w:basedOn w:val="Normal"/><w:pPr><w:jc w:val="center"/></w:pPr><w:rPr><w:b/><w:sz w:val="44"/></w:rPr></w:style>
<w:style w:type="paragraph" w:styleId="Heading1"><w:name w:val="heading 1"/><w:basedOn w:val="Normal"/><w:pPr><w:spacing w:before="240" w:after="80"/></w:pPr><w:rPr><w:color w:val="2E74B5"/><w:sz w:val="32"/></w:rPr></w:style>
<w:style w:type="paragraph" w:styleId="Heading2"><w:name w:val="heading 2"/><w:basedOn w:val="Heading1"/><w:rPr><w:b/><w:sz w:val="26"/></w:rPr></w:style>
<w:style w:type="paragraph" w:styleId="ListParagraph"><w:basedOn w:val="Normal"/><w:pPr><w:spacing w:after="40"/></w:pPr></w:style>
<w:style w:type="character" w:styleId="Strong"><w:rPr><w:b/></w:rPr></w:style>
</w:styles>'''


def level(i, fmt, text, left):
    return (f'<w:lvl w:ilvl="{i}"><w:start w:val="1"/><w:numFmt w:val="{fmt}"/><w:lvlText w:val="{text}"/>'
            f'<w:pPr><w:ind w:left="{left}" w:hanging="360"/></w:pPr></w:lvl>')


NUMBERING = HEAD + f'''<w:numbering {NS}>
<w:abstractNum w:abstractNumId="0">{level(0, "bullet", chr(0xf0b7), 720)}{level(1, "bullet", "o", 1440)}</w:abstractNum>
<w:abstractNum w:abstractNumId="1">{level(0, "decimal", "%1.", 720)}{level(1, "lowerLetter", "%2)", 1440)}</w:abstractNum>
<w:num w:numId="1"><w:abstractNumId w:val="0"/></w:num>
<w:num w:numId="2"><w:abstractNumId w:val="1"/></w:num>
</w:numbering>'''

RELS = HEAD + '''<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
<Relationship Id="rId4" Type="x/image" Target="media/image1.png"/>
<Relationship Id="rId5" Type="x/image" Target="media/missing.emf"/>
</Relationships>'''

FOOTNOTES = HEAD + f'''<w:footnotes {NS}>
<w:footnote w:type="separator" w:id="-1"><w:p/></w:footnote>
<w:footnote w:id="1">{para(run("Source : le manuel de géographie, page 42."), '<w:spacing w:after="0"/>')}</w:footnote>
</w:footnotes>'''


def homework():
    b = []
    b.append(para(run("Les fleuves de France"), style("Title")))
    b.append(para(run("Devoir de géographie — Zoë, 5ᵉ", '<w:i/><w:color w:val="666666"/>'), '<w:jc w:val="center"/>'))
    b.append(para(run("1. Introduction"), style("Heading1")))
    b.append(para(run("La France compte cinq grands fleuves. ") + run("La Loire", '<w:rStyle w:val="Strong"/>')
                  + run(" est le plus long : environ 1 006 km. L’eau coule « d’est en ouest », "
                        "et son bassin couvre près d’un cinquième du pays. Cœur, œuvre, garçon, Noël, 12 €.")
                  + '<w:r><w:rPr><w:vertAlign w:val="superscript"/></w:rPr><w:footnoteReference w:id="1"/></w:r>'))
    b.append(para(run("Words can be ") + run("bold", "<w:b/>") + run(", ") + run("italic", "<w:i/>") + run(", ")
                  + run("both", "<w:b/><w:i/>") + run(", ") + run("underlined", '<w:u w:val="single"/>') + run(", ")
                  + run("struck out", "<w:strike/>") + run(", ") + run("highlighted", '<w:highlight w:val="yellow"/>')
                  + run(", ") + run("red", '<w:color w:val="C00000"/>') + run(" or ") + run("big", '<w:sz w:val="36"/>')
                  + run(". H") + run("2", '<w:vertAlign w:val="subscript"/>') + run("O and x")
                  + run("2", '<w:vertAlign w:val="superscript"/>') + run(". ")
                  + '<w:del w:id="1"><w:r><w:delText>DELETED WORDS</w:delText></w:r></w:del>'
                  + '<w:ins w:id="2">' + run("Inserted words stay. ") + '</w:ins>'
                  + '<w:hyperlink r:id="rId9">' + run("A link") + '</w:hyperlink>'
                  + run(" hidden", "<w:vanish/>") + run(" Emoji: \U0001F600 &lt; entity: ")
                  + '<w:r><w:t>&#233;t&#xE9; &amp; co</w:t></w:r>'))
    b.append(para(run("Les affluents"), style("Heading2")))
    b.append(item(1, 0, "L’Allier") + item(1, 0, "Le Cher, qui passe sous le château de Chenonceau et continue "
                                                    "encore longtemps pour que la ligne soit coupée") + item(1, 1, "à Tours")
             + item(1, 0, "La Vienne"))
    b.append(para(run("Étapes du travail :")))
    b.append(item(2, 0, "Lire la leçon") + item(2, 1, "la carte") + item(2, 1, "le texte") + item(2, 0, "Faire le tableau")
             + item(2, 1, "encore a)") + item(2, 0, "Relire"))
    grid = '<w:tblGrid><w:gridCol w:w="3000"/><w:gridCol w:w="2000"/><w:gridCol w:w="4000"/></w:tblGrid>'
    shade = '<w:shd w:val="clear" w:fill="1F4E79"/>'
    table = ("<w:tbl>" + grid + "<w:tr>" + cell("Fleuve", shade, "<w:b/>") + cell("km", shade, "<w:b/>")
             + cell("Se jette dans", shade, "<w:b/>") + "</w:tr><w:tr>" + cell("Loire") + cell("1006")
             + cell("l’océan Atlantique", '<w:vMerge w:val="restart"/>') + "</w:tr><w:tr>" + cell("Garonne") + cell("647")
             + cell("", "<w:vMerge/>") + "</w:tr><w:tr>"
             + cell("Une case sur toute la largeur du tableau", '<w:gridSpan w:val="3"/><w:shd w:fill="DEEAF6"/>')
             + "</w:tr></w:tbl>")
    b.append(table)
    b.append(para(picture("rId4", 4572000, 2286000), '<w:jc w:val="center"/>'))
    b.append(para(picture("rId5", 914400, 914400)))
    b.append(para('<w:r><w:drawing><wp:inline><wp:extent cx="100" cy="100"/><a:graphic><a:graphicData><c:chart r:id="rId7"/>'
                  '</a:graphicData></a:graphic></wp:inline></w:drawing></w:r>'))
    box = f"<w:txbxContent>{para(run('Texte dans un cadre.'))}</w:txbxContent>"
    b.append(para(run("Avant le cadre. ")
                  + f'<w:r><mc:AlternateContent><mc:Choice><w:drawing>{box}</w:drawing></mc:Choice>'
                    f'<mc:Fallback><w:pict>{box}</w:pict></mc:Fallback></mc:AlternateContent></w:r>'
                  + run("Après le cadre.")))
    b.append(para('<w:r><w:br w:type="page"/></w:r>'))
    b.append(para(run("Page deux"), style("Heading1")))
    b.append(para(run("Nom\tClasse\tNote") + '<w:r><w:br/><w:t>Alex</w:t><w:tab/><w:t>5B</w:t><w:tab/><w:t>17/20</w:t></w:r>'))
    b.append(para(run("Aligné à droite."), '<w:jc w:val="right"/>'))
    b.append(para(run("Un retrait de première ligne, puis un texte assez long pour passer à la ligne suivante au moins une fois."),
                  '<w:ind w:left="720" w:firstLine="480"/>'))
    b.append(para(run("Unmotextrêmementlongquinetientpassuruneseulelignedutoutmêmeenessayantvraimentfort")))
    b.append("<w:sectPr/>")
    return "".join(b)


def document(body):
    return HEAD + f"<w:document {NS}><w:body>{body}</w:body></w:document>"


def save(path, doc, extras=True):
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("[Content_Types].xml", HEAD + "<Types/>", zipfile.ZIP_STORED)
        z.writestr("word/document.xml", doc)
        if extras:
            z.writestr("word/styles.xml", STYLES)
            z.writestr("word/numbering.xml", NUMBERING)
            z.writestr("word/_rels/document.xml.rels", RELS)
            z.writestr("word/footnotes.xml", FOOTNOTES)
            z.writestr("word/media/image1.png", png(600, 300))


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    at = lambda n: os.path.join(out, n)
    save(at("homework.docx"), document(homework()))
    long_body = "".join(para(run(f"Paragraph {i}: " + "the quick brown fox jumps over the lazy dog. " * 4))
                        for i in range(3000))
    save(at("long.docx"), document(long_body))
    save(at("plain.docx"), document(para(run("")) + "<w:sectPr/>"), extras=False)
    whole = open(at("homework.docx"), "rb").read()
    open(at("broken.docx"), "wb").write(whole[:len(whole) // 2])
    save(at("badxml.docx"), document(homework())[:3000])
    deep = para(run("bottom"))
    for _ in range(12):
        deep = f"<w:tbl><w:tr><w:tc>{deep}</w:tc></w:tr></w:tbl>"
    boxes = para(run("in"))
    for _ in range(15):
        boxes = para(f"<w:r><w:pict><w:txbxContent>{boxes}</w:txbxContent></w:pict></w:r>")
    save(at("deep.docx"), document(deep + boxes + "<w:x>" * 500 + "</w:x>" * 500))
    open(at("old.docx"), "wb").write(bytes.fromhex("d0cf11e0a1b11ae1") + bytes(2000))


if __name__ == "__main__":
    main()

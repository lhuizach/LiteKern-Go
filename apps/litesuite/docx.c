/* Reading a Word document (docx.h): word/document.xml, with the looks from
 * styles.xml, list numbers from numbering.xml, pictures through the .rels file,
 * and footnotes. No calls to the system here, so tests/litesuite checks it on
 * its own, damaged files included. */
#include "docx.h"
#include "xml.h"
#include "kernel/text.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PART_LIMIT (32u * 1024 * 1024)
#define TEXT_LIMIT (2u * 1000 * 1000)
#define RUN_LIMIT 200000
#define BLOCK_LIMIT 60000
#define STYLE_LIMIT 1000
#define LIST_LIMIT 200
#define REL_LIMIT 2000
#define TABLE_DEPTH 3
#define COL_LIMIT 40
#define ROW_LIMIT 4000

/* --- how things look ------------------------------------------------------------------ */

/* A property is only passed on if it was said (`has`). */
#define R_SIZE   0x100
#define R_COLOUR 0x200
#define R_BACK   0x400
#define R_HIDDEN 0x800               /* a flag, like the RUN_ ones */

struct rlook {
    unsigned has;               /* RUN_ bits and R_ ones */
    unsigned flags;
    int half_points;
    uint32_t colour, back;
};

#define P_ALIGN   1
#define P_LEFT    2
#define P_FIRST   4
#define P_RIGHT   8
#define P_BEFORE  16
#define P_AFTER   32
#define P_SPACING 64
#define P_NUM     128
#define P_LEVEL   256
#define P_BACK    512

struct plook {
    unsigned has;
    int align, left, first, right, before, after, spacing, num, level;
    uint32_t back;
};

static void rmerge(struct rlook *to, const struct rlook *from)
{
    unsigned bits = from->has & (0xff | R_HIDDEN);
    to->flags = (to->flags & ~bits) | (from->flags & bits);
    if (from->has & R_SIZE)
        to->half_points = from->half_points;
    if (from->has & R_COLOUR)
        to->colour = from->colour;
    if (from->has & R_BACK)
        to->back = from->back;
    to->has |= from->has;
}

static void pmerge(struct plook *to, const struct plook *from)
{
#define TAKE(bit, field) if (from->has & (bit)) to->field = from->field
    TAKE(P_ALIGN, align);
    TAKE(P_LEFT, left);
    TAKE(P_FIRST, first);
    TAKE(P_RIGHT, right);
    TAKE(P_BEFORE, before);
    TAKE(P_AFTER, after);
    TAKE(P_SPACING, spacing);
    TAKE(P_NUM, num);
    TAKE(P_LEVEL, level);
    TAKE(P_BACK, back);
#undef TAKE
    to->has |= from->has;
}

struct style {
    char id[64], based_on[64];
    struct rlook r;
    struct plook p;
};

struct level {
    int used, start, left, first, has_indent;
    char format[16], text[24];
};

struct abstract_list {
    int id;
    struct level level[9];
    int count[9], started[9];
};

struct list {
    int id, abstract;
    int start[9];               /* an override, or -1 */
    int restarted;
};

struct rel {
    char id[24], target[160];
};

struct note {
    int id, number;
};

struct reader {
    struct docx *d;
    struct style *style;
    int nstyle;
    int default_style;          /* the paragraphs' */
    struct rlook rdefault;
    struct plook pdefault;
    struct abstract_list *abs;
    int nabs;
    struct list *list;
    int nlist;
    struct rel *rel;
    int nrel;
    struct note footnote[400];
    int nfootnote;
    int tables;                 /* how deep in tables */
    int failed;
};

/* --- small readers -------------------------------------------------------------------- */

static void copy(char *to, const char *from, size_t room)
{
    size_t n = strlen(from);
    if (n >= room)
        n = room - 1;
    memcpy(to, from, n);
    to[n] = 0;
}

/* <w:b/>, <w:b w:val="1"/> are on; w:val "0", "false", "none" and "off" are off. */
static int on(const struct xml *x)
{
    char v[16];
    if (!xml_attr(x, "w:val", v, sizeof(v)))
        return 1;
    return strcmp(v, "0") && strcmp(v, "false") && strcmp(v, "none") && strcmp(v, "off");
}

static uint32_t hex_colour(const char *s)
{
    uint32_t v = 0;
    int n = 0;
    for (; s[n]; n++) {
        int c = s[n] | 32, digit = s[n] >= '0' && s[n] <= '9' ? s[n] - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (digit < 0 || n >= 6)
            return DX_NO_COLOUR;
        v = v << 4 | (uint32_t)digit;
    }
    return n == 6 ? v : DX_NO_COLOUR;
}

static uint32_t named_highlight(const char *s)
{
    static const struct { const char *name; uint32_t c; } names[] = {
        { "yellow", 0xfff066 }, { "green", 0x80f080 }, { "cyan", 0x80f0f0 }, { "magenta", 0xf890f8 },
        { "blue", 0x90a8ff }, { "red", 0xff9090 }, { "lightGray", 0xd8d8d8 }, { "darkGray", 0xa8a8a8 },
        { "darkYellow", 0xc8b848 }, { "darkGreen", 0x70b070 }, { "darkCyan", 0x70b0b0 },
        { "darkBlue", 0x8090d0 }, { "darkRed", 0xd08080 }, { "darkMagenta", 0xc088c0 },
    };
    for (unsigned i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if (!strcmp(s, names[i].name))
            return names[i].c;
    return DX_NO_COLOUR;
}

static int clamp(long v, long lo, long hi)
{
    return (int)(v < lo ? lo : v > hi ? hi : v);
}

/* The children of a <w:rPr>; the reader is on its start. */
static void read_rpr(struct xml *x, struct rlook *r, char *style, int style_room)
{
    int depth = x->depth;
    while (xml_child(x, depth)) {
        char v[64];
        unsigned bit = 0;
        if (xml_is(x, "w:b"))
            bit = RUN_BOLD;
        else if (xml_is(x, "w:i"))
            bit = RUN_ITALIC;
        else if (xml_is(x, "w:u"))
            bit = RUN_UNDERLINE;
        else if (xml_is(x, "w:strike") || xml_is(x, "w:dstrike"))
            bit = RUN_STRIKE;
        else if (xml_is(x, "w:caps") || xml_is(x, "w:smallCaps"))
            bit = RUN_CAPS;
        if (bit) {
            r->has |= bit;
            r->flags = on(x) ? r->flags | bit : r->flags & ~bit;
        } else if (xml_is(x, "w:sz")) {
            r->has |= R_SIZE;
            r->half_points = clamp(xml_attr_num(x, "w:val", 22), 8, 200);
        } else if (xml_is(x, "w:color")) {
            xml_attr(x, "w:val", v, sizeof(v));
            r->has |= R_COLOUR;
            r->colour = hex_colour(v);
        } else if (xml_is(x, "w:highlight")) {
            xml_attr(x, "w:val", v, sizeof(v));
            r->has |= R_BACK;
            r->back = named_highlight(v);
        } else if (xml_is(x, "w:shd")) {
            xml_attr(x, "w:fill", v, sizeof(v));
            if (hex_colour(v) != DX_NO_COLOUR) {
                r->has |= R_BACK;
                r->back = hex_colour(v);
            }
        } else if (xml_is(x, "w:vertAlign")) {
            xml_attr(x, "w:val", v, sizeof(v));
            r->has |= RUN_SUPER | RUN_SUB;
            r->flags &= ~(unsigned)(RUN_SUPER | RUN_SUB);
            r->flags |= !strcmp(v, "superscript") ? RUN_SUPER : !strcmp(v, "subscript") ? RUN_SUB : 0;
        } else if (xml_is(x, "w:vanish")) {
            r->has |= R_HIDDEN;
            r->flags = on(x) ? r->flags | R_HIDDEN : r->flags & ~(unsigned)R_HIDDEN;
        } else if (style && xml_is(x, "w:rStyle")) {
            xml_attr(x, "w:val", style, style_room);
        }
    }
}

static void read_indent(const struct xml *x, struct plook *p)
{
    long left = xml_attr_num(x, "w:left", xml_attr_num(x, "w:start", -100000));
    if (left != -100000) {
        p->has |= P_LEFT;
        p->left = clamp(left, -1440, 14400);
    }
    long right = xml_attr_num(x, "w:right", xml_attr_num(x, "w:end", -100000));
    if (right != -100000) {
        p->has |= P_RIGHT;
        p->right = clamp(right, 0, 14400);
    }
    long first = xml_attr_num(x, "w:firstLine", -100000), hang = xml_attr_num(x, "w:hanging", -100000);
    if (first != -100000 || hang != -100000) {
        p->has |= P_FIRST;
        p->first = hang != -100000 ? -clamp(hang, 0, 14400) : clamp(first, -14400, 14400);
    }
}

/* The children of a <w:pPr>. */
static void read_ppr(struct xml *x, struct plook *p, char *style, int style_room, struct rlook *mark)
{
    int depth = x->depth;
    while (xml_child(x, depth)) {
        char v[32];
        if (style && xml_is(x, "w:pStyle")) {
            xml_attr(x, "w:val", style, style_room);
        } else if (xml_is(x, "w:jc")) {
            xml_attr(x, "w:val", v, sizeof(v));
            p->has |= P_ALIGN;
            p->align = !strcmp(v, "center") ? DX_CENTRE : !strcmp(v, "right") || !strcmp(v, "end") ? DX_RIGHT : DX_LEFT;
        } else if (xml_is(x, "w:ind")) {
            read_indent(x, p);
        } else if (xml_is(x, "w:spacing")) {
            long before = xml_attr_num(x, "w:before", -1), after = xml_attr_num(x, "w:after", -1);
            long line = xml_attr_num(x, "w:line", -1);
            if (before >= 0) {
                p->has |= P_BEFORE;
                p->before = clamp(before, 0, 2880);
            }
            if (after >= 0) {
                p->has |= P_AFTER;
                p->after = clamp(after, 0, 2880);
            }
            xml_attr(x, "w:lineRule", v, sizeof(v));
            if (line > 0 && (!v[0] || !strcmp(v, "auto"))) {
                p->has |= P_SPACING;
                p->spacing = clamp(line, 200, 720);
            }
        } else if (xml_is(x, "w:shd")) {
            xml_attr(x, "w:fill", v, sizeof(v));
            if (hex_colour(v) != DX_NO_COLOUR) {
                p->has |= P_BACK;
                p->back = hex_colour(v);
            }
        } else if (xml_is(x, "w:numPr")) {
            int d = x->depth;
            while (xml_child(x, d)) {
                if (xml_is(x, "w:numId")) {
                    p->has |= P_NUM;
                    p->num = clamp(xml_attr_num(x, "w:val", 0), 0, 1000000);
                } else if (xml_is(x, "w:ilvl")) {
                    p->has |= P_LEVEL;
                    p->level = clamp(xml_attr_num(x, "w:val", 0), 0, 8);
                }
            }
        } else if (mark && xml_is(x, "w:rPr")) {
            read_rpr(x, mark, 0, 0);
        }
    }
}

/* --- the parts beside the document ---------------------------------------------------- */

static uint8_t *open_part(struct reader *rd, const char *name, struct xml *x)
{
    size_t len = 0;
    uint8_t *data = zip_read(&rd->d->zip, name, PART_LIMIT, &len);
    if (data)
        xml_init(x, data, len);
    return data;
}

static struct style *find_style(struct reader *rd, const char *id)
{
    for (int i = 0; id[0] && i < rd->nstyle; i++)
        if (!strcmp(rd->style[i].id, id))
            return &rd->style[i];
    return 0;
}

static void read_styles(struct reader *rd)
{
    struct xml x;
    uint8_t *data = open_part(rd, "word/styles.xml", &x);
    if (!data)
        return;
    rd->style = calloc(STYLE_LIMIT, sizeof(*rd->style));
    if (rd->style && xml_child(&x, 0)) {
        while (xml_child(&x, 1)) {
            if (xml_is(&x, "w:docDefaults")) {
                int d = x.depth;
                while (xml_child(&x, d)) {
                    int isr = xml_is(&x, "w:rPrDefault"), isp = xml_is(&x, "w:pPrDefault"), e = x.depth;
                    while ((isr || isp) && xml_child(&x, e)) {
                        if (isr && xml_is(&x, "w:rPr"))
                            read_rpr(&x, &rd->rdefault, 0, 0);
                        else if (isp && xml_is(&x, "w:pPr"))
                            read_ppr(&x, &rd->pdefault, 0, 0, 0);
                    }
                }
            } else if (xml_is(&x, "w:style") && rd->nstyle < STYLE_LIMIT) {
                struct style *s = &rd->style[rd->nstyle];
                char type[16], is_default[8];
                xml_attr(&x, "w:styleId", s->id, sizeof(s->id));
                xml_attr(&x, "w:type", type, sizeof(type));
                xml_attr(&x, "w:default", is_default, sizeof(is_default));
                if (!strcmp(type, "paragraph") && (!strcmp(is_default, "1") || !strcmp(is_default, "true")))
                    rd->default_style = rd->nstyle;
                int d = x.depth;
                while (xml_child(&x, d)) {
                    if (xml_is(&x, "w:basedOn"))
                        xml_attr(&x, "w:val", s->based_on, sizeof(s->based_on));
                    else if (xml_is(&x, "w:pPr"))
                        read_ppr(&x, &s->p, 0, 0, 0);
                    else if (xml_is(&x, "w:rPr"))
                        read_rpr(&x, &s->r, 0, 0);
                }
                rd->nstyle++;
            }
        }
    }
    free(data);
}

/* A style over what's there: the ones it is based on first. */
static void apply_style(struct reader *rd, const struct style *s, struct plook *p, struct rlook *r)
{
    const struct style *chain[12];
    int n = 0;
    while (s && n < 12) {
        chain[n++] = s;
        s = find_style(rd, s->based_on);
    }
    while (n--) {
        if (p)
            pmerge(p, &chain[n]->p);
        if (r)
            rmerge(r, &chain[n]->r);
    }
}

static struct abstract_list *find_abstract(struct reader *rd, int id)
{
    for (int i = 0; i < rd->nabs; i++)
        if (rd->abs[i].id == id)
            return &rd->abs[i];
    return 0;
}

static void read_numbering(struct reader *rd)
{
    struct xml x;
    uint8_t *data = open_part(rd, "word/numbering.xml", &x);
    if (!data)
        return;
    rd->abs = calloc(LIST_LIMIT, sizeof(*rd->abs));
    rd->list = calloc(LIST_LIMIT, sizeof(*rd->list));
    if (rd->abs && rd->list && xml_child(&x, 0)) {
        while (xml_child(&x, 1)) {
            if (xml_is(&x, "w:abstractNum") && rd->nabs < LIST_LIMIT) {
                struct abstract_list *a = &rd->abs[rd->nabs++];
                a->id = (int)xml_attr_num(&x, "w:abstractNumId", -1);
                int d = x.depth;
                while (xml_child(&x, d)) {
                    if (!xml_is(&x, "w:lvl"))
                        continue;
                    long i = xml_attr_num(&x, "w:ilvl", -1);
                    if (i < 0 || i > 8)
                        continue;
                    struct level *l = &a->level[i];
                    l->used = 1;
                    l->start = 1;
                    int e = x.depth;
                    while (xml_child(&x, e)) {
                        if (xml_is(&x, "w:start")) {
                            l->start = clamp(xml_attr_num(&x, "w:val", 1), 0, 100000);
                        } else if (xml_is(&x, "w:numFmt")) {
                            xml_attr(&x, "w:val", l->format, sizeof(l->format));
                        } else if (xml_is(&x, "w:lvlText")) {
                            xml_attr(&x, "w:val", l->text, sizeof(l->text));
                        } else if (xml_is(&x, "w:pPr")) {
                            struct plook p = { 0 };
                            read_ppr(&x, &p, 0, 0, 0);
                            if (p.has & (P_LEFT | P_FIRST)) {
                                l->has_indent = 1;
                                l->left = p.has & P_LEFT ? p.left : 0;
                                l->first = p.has & P_FIRST ? p.first : 0;
                            }
                        }
                    }
                }
            } else if (xml_is(&x, "w:num") && rd->nlist < LIST_LIMIT) {
                struct list *l = &rd->list[rd->nlist++];
                l->id = (int)xml_attr_num(&x, "w:numId", -1);
                l->abstract = -1;
                for (int i = 0; i < 9; i++)
                    l->start[i] = -1;
                int d = x.depth;
                while (xml_child(&x, d)) {
                    if (xml_is(&x, "w:abstractNumId")) {
                        l->abstract = (int)xml_attr_num(&x, "w:val", -1);
                    } else if (xml_is(&x, "w:lvlOverride")) {
                        long i = xml_attr_num(&x, "w:ilvl", -1);
                        int e = x.depth;
                        while (xml_child(&x, e))
                            if (xml_is(&x, "w:startOverride") && i >= 0 && i <= 8)
                                l->start[i] = clamp(xml_attr_num(&x, "w:val", 1), 0, 100000);
                    }
                }
            }
        }
    }
    free(data);
}

static void format_number(int n, const char *format, char *out, int room)
{
    if (!strcmp(format, "lowerLetter") || !strcmp(format, "upperLetter")) {
        int base = format[0] == 'l' ? 'a' : 'A', times = n > 0 ? (n - 1) / 26 + 1 : 1, k = 0;
        for (; k < times && k < 3 && k < room - 1; k++)
            out[k] = (char)(base + (n > 0 ? (n - 1) % 26 : 0));
        out[k] = 0;
    } else if ((!strcmp(format, "lowerRoman") || !strcmp(format, "upperRoman")) && n > 0 && n < 4000) {
        static const int value[] = { 1000, 900, 500, 400, 100, 90, 50, 40, 10, 9, 5, 4, 1 };
        static const char *const sign[] = { "m", "cm", "d", "cd", "c", "xc", "l", "xl", "x", "ix", "v", "iv", "i" };
        char r[32] = { 0 };
        for (int i = 0; i < 13; i++)
            while (n >= value[i] && strlen(r) < sizeof(r) - 3) {
                strcat(r, sign[i]);
                n -= value[i];
            }
        if (format[0] == 'u')
            for (char *c = r; *c; c++)
                *c = (char)(*c - 32);
        copy(out, r, (size_t)room);
    } else {
        snprintf(out, (size_t)room, "%d", n);
    }
}

/* This paragraph is the next of list `num` at `level`: its bullet or number, and the list's indent. */
static void list_item(struct reader *rd, int num, int level, char *label, int room, struct plook *indent)
{
    struct list *l = 0;
    label[0] = 0;
    for (int i = 0; i < rd->nlist; i++)
        if (rd->list[i].id == num)
            l = &rd->list[i];
    struct abstract_list *a = l ? find_abstract(rd, l->abstract) : 0;
    if (!a || !a->level[level].used)
        return;
    const struct level *v = &a->level[level];
    if (!l->restarted) {                        /* a list that starts over does so once */
        l->restarted = 1;
        for (int i = 0; i < 9; i++)
            if (l->start[i] >= 0) {
                a->count[i] = l->start[i] - 1;
                a->started[i] = 1;
            }
    }
    a->count[level] = a->started[level] ? a->count[level] + 1 : v->start;
    a->started[level] = 1;
    for (int i = level + 1; i < 9; i++)
        a->started[i] = 0;
    if (v->has_indent) {
        indent->has |= P_LEFT | P_FIRST;
        indent->left = v->left;
        indent->first = v->first;
    } else {
        indent->has |= P_LEFT | P_FIRST;
        indent->left = 720 * (level + 1);
        indent->first = -360;
    }
    if (!strcmp(v->format, "bullet")) {
        copy(label, level ? "\xe2\x80\x93" : "\xe2\x80\xa2", (size_t)room);     /* the fonts' own symbols */
        return;
    }
    if (!strcmp(v->format, "none"))
        return;
    int n = 0;
    for (const char *s = v->text; *s && n < room - 1; s++) {
        if (s[0] == '%' && s[1] >= '1' && s[1] <= '9') {
            int i = s[1] - '1';
            char part[16];
            format_number(a->started[i] ? a->count[i] : a->level[i].start, a->level[i].format, part, sizeof(part));
            for (const char *c = part; *c && n < room - 1; c++)
                label[n++] = *c;
            s++;
        } else {
            label[n++] = *s;
        }
    }
    label[n] = 0;
}

static void read_rels(struct reader *rd)
{
    struct xml x;
    uint8_t *data = open_part(rd, "word/_rels/document.xml.rels", &x);
    if (!data)
        return;
    rd->rel = calloc(REL_LIMIT, sizeof(*rd->rel));
    if (rd->rel && xml_child(&x, 0)) {
        while (xml_child(&x, 1) && rd->nrel < REL_LIMIT) {
            if (!xml_is(&x, "Relationship"))
                continue;
            struct rel *r = &rd->rel[rd->nrel];
            char mode[16];
            xml_attr(&x, "Id", r->id, sizeof(r->id));
            xml_attr(&x, "Target", r->target, sizeof(r->target));
            xml_attr(&x, "TargetMode", mode, sizeof(mode));
            if (strcmp(mode, "External"))
                rd->nrel++;
        }
    }
    free(data);
}

/* --- building the document ------------------------------------------------------------ */

static void *grow(void *v, int *cap, int need, size_t each)
{
    if (need <= *cap)
        return v;
    int to = *cap ? *cap * 2 : 16;
    while (to < need)
        to *= 2;
    void *more = realloc(v, (size_t)to * each);
    if (more)
        *cap = to;
    return more;
}

static struct dx_block *add_block(struct reader *rd, struct dx_blocks *list, int kind)
{
    if (rd->d->nblocks >= BLOCK_LIMIT) {
        rd->d->cut = 1;
        return 0;
    }
    struct dx_block *v = grow(list->v, &list->cap, list->n + 1, sizeof(*v));
    if (!v) {
        rd->failed = 1;
        return 0;
    }
    list->v = v;
    struct dx_block *b = &v[list->n++];
    memset(b, 0, sizeof(*b));
    b->kind = kind;
    b->back = DX_NO_COLOUR;
    b->spacing = 240;
    rd->d->nblocks++;
    return b;
}

static void add_note_block(struct reader *rd, struct dx_blocks *list, const char *note)
{
    if (list->n && list->v[list->n - 1].kind == DX_NOTE && list->v[list->n - 1].note == note)
        return;                                 /* one is enough for a row of the same */
    struct dx_block *b = add_block(rd, list, DX_NOTE);
    if (b)
        b->note = note;
}

/* A paragraph being read: its runs (kept together here, since a text box in the
 * middle of it makes runs of its own), and what has to follow it. */
struct para {
    struct rlook base;          /* what its runs start from */
    struct plook look;
    struct dx_run *run;
    int nrun, cap_run;
    struct dx_blocks after;     /* pictures, boxes, notes */
};

/* One character onto the end of the document's text, in a run that looks like `look`. */
static void add_char(struct reader *rd, uint32_t cp, const struct rlook *look, struct para *p)
{
    struct docx *d = rd->d;
    if (look->flags & R_HIDDEN)
        return;                                 /* hidden text */
    if (d->ntext >= TEXT_LIMIT) {
        d->cut = 1;
        return;
    }
    if (d->ntext == d->cap_text) {
        size_t cap = d->cap_text ? d->cap_text * 2 : 4096;
        uint32_t *t = realloc(d->text, cap * sizeof(*t));
        if (!t) {
            rd->failed = 1;
            return;
        }
        d->text = t;
        d->cap_text = cap;
    }
    struct dx_run want = { (uint32_t)d->ntext, 0, (uint16_t)look->half_points, (uint16_t)(look->flags & 0xff),
                           look->colour, look->back };
    struct dx_run *r = p->nrun ? &p->run[p->nrun - 1] : 0;
    if (!r || r->start + r->len != want.start || r->half_points != want.half_points || r->flags != want.flags ||
        r->colour != want.colour || r->back != want.back) {
        struct dx_run *v = d->nrun + p->nrun < RUN_LIMIT ? grow(p->run, &p->cap_run, p->nrun + 1, sizeof(*v)) : 0;
        if (!v) {
            d->cut = 1;
            return;
        }
        p->run = v;
        r = &v[p->nrun++];
        *r = want;
    }
    d->text[d->ntext++] = cp;
    r->len++;
}

static void add_text(struct reader *rd, const char *utf8, const struct rlook *look, struct para *p)
{
    int len = (int)strlen(utf8);
    for (int i = 0; i < len;) {
        uint32_t cp;
        i += text_utf8_next(utf8 + i, len - i, &cp);
        add_char(rd, cp, look, p);
    }
}

/* The paragraph's runs onto the document's, in one piece. */
static int keep_runs(struct reader *rd, struct para *p, int *first)
{
    struct docx *d = rd->d;
    int n = p->nrun;
    *first = d->nrun;
    if (n) {
        struct dx_run *v = grow(d->run, &d->cap_run, d->nrun + n, sizeof(*v));
        if (v) {
            d->run = v;
            memcpy(v + d->nrun, p->run, (size_t)n * sizeof(*v));
            d->nrun += n;
        } else {
            rd->failed = 1;
            n = 0;
        }
    }
    free(p->run);
    p->run = 0;
    return n;
}

static void read_blocks(struct reader *rd, struct xml *x, struct dx_blocks *to);
static void free_blocks(struct dx_blocks *list, int own);

static int add_image(struct reader *rd, const char *rel_id)
{
    struct docx *d = rd->d;
    for (int i = 0; i < rd->nrel; i++) {
        if (strcmp(rd->rel[i].id, rel_id))
            continue;
        char part[sizeof(d->image[0].part)];
        const char *t = rd->rel[i].target;
        if (t[0] == '/')
            snprintf(part, sizeof(part), "%s", t + 1);
        else
            snprintf(part, sizeof(part), "word/%.150s", t);
        for (int k = 0; k < d->nimage; k++)
            if (!strcmp(d->image[k].part, part))
                return k;
        struct dx_image *v = d->nimage < REL_LIMIT ? grow(d->image, &d->cap_image, d->nimage + 1, sizeof(*v)) : 0;
        if (!v)
            return -1;
        d->image = v;
        memcpy(v[d->nimage].part, part, sizeof(part));
        return d->nimage++;
    }
    return -1;
}

/* What's inside a <w:drawing>, <w:pict> or <w:object>: a picture, text in a box, or something else. */
struct drawing {
    char rel[24];
    int width, height;
    const char *what;
    int boxes;
};

static void walk_drawing(struct reader *rd, struct xml *x, struct drawing *g, struct para *p)
{
    int depth = x->depth;
    while (xml_child(x, depth)) {
        if (xml_is(x, "wp:extent")) {
            g->width = clamp(xml_attr_num(x, "cx", 0), 0, 100000000);
            g->height = clamp(xml_attr_num(x, "cy", 0), 0, 100000000);
        } else if (xml_is(x, "a:blip")) {
            xml_attr(x, "r:embed", g->rel, sizeof(g->rel));
        } else if (xml_is(x, "v:imagedata")) {
            xml_attr(x, "r:id", g->rel, sizeof(g->rel));
        } else if (xml_is(x, "c:chart")) {
            g->what = "A chart isn't shown here.";
        } else if (xml_is(x, "dgm:relIds")) {
            g->what = "A diagram isn't shown here.";
        } else if (xml_is(x, "w:txbxContent")) {
            g->boxes++;
            add_note_block(rd, &p->after, "Text from a box:");
            read_blocks(rd, x, &p->after);
            continue;
        }
        walk_drawing(rd, x, g, p);          /* xml.h keeps the depth bounded */
    }
}

static void read_drawing(struct reader *rd, struct xml *x, struct para *p)
{
    struct drawing g = { .what = 0 };
    walk_drawing(rd, x, &g, p);
    if (g.rel[0]) {
        int image = add_image(rd, g.rel);
        struct dx_block *b = image >= 0 ? add_block(rd, &p->after, DX_IMAGE) : 0;
        if (b) {
            b->image = image;
            b->width_emu = g.width;
            b->height_emu = g.height;
            b->align = p->look.align;
        } else if (image < 0) {
            add_note_block(rd, &p->after, "A picture isn't shown here.");
        }
    } else if (!g.boxes) {
        add_note_block(rd, &p->after, g.what ? g.what : "A drawing isn't shown here.");
    }
}

/* The children of a <w:r>, or of the part of an AlternateContent inside one. */
static void read_run_content(struct reader *rd, struct xml *x, struct para *p, struct rlook *look)
{
    int depth = x->depth;
    while (xml_child(x, depth)) {
        if (xml_is(x, "w:rPr")) {
            struct rlook direct = { 0 };
            char style[64] = { 0 };
            read_rpr(x, &direct, style, sizeof(style));
            apply_style(rd, find_style(rd, style), 0, look);
            rmerge(look, &direct);
        } else if (xml_is(x, "w:t")) {
            int d = x->depth;
            for (;;) {
                enum xml_kind k = xml_next(x);
                if (k == XML_TEXT) {
                    int at = 0;
                    uint32_t cp;
                    while (xml_char(x->text, &at, x->cdata, &cp))
                        add_char(rd, cp == '\n' || cp == '\r' || cp == '\t' ? ' ' : cp, look, p);
                } else if (k != XML_START && !(k == XML_END && x->depth >= d)) {
                    break;
                }
            }
        } else if (xml_is(x, "w:tab") || xml_is(x, "w:ptab")) {
            add_char(rd, '\t', look, p);
        } else if (xml_is(x, "w:br") || xml_is(x, "w:cr")) {
            char type[16];
            xml_attr(x, "w:type", type, sizeof(type));
            if (!strcmp(type, "page")) {
                add_block(rd, &p->after, DX_RULE);
            } else {
                add_char(rd, '\n', look, p);
            }
        } else if (xml_is(x, "w:noBreakHyphen")) {
            add_char(rd, '-', look, p);
        } else if (xml_is(x, "w:sym")) {
            add_char(rd, 0x2022, look, p);       /* from a symbol font we don't have */
        } else if (xml_is(x, "w:drawing") || xml_is(x, "w:pict") || xml_is(x, "w:object")) {
            read_drawing(rd, x, p);
        } else if (xml_is(x, "w:footnoteReference") && rd->nfootnote < 400) {
            struct note *n = &rd->footnote[rd->nfootnote];
            n->id = (int)xml_attr_num(x, "w:id", -1);
            n->number = ++rd->nfootnote;
            struct rlook up = *look;
            up.flags |= RUN_SUPER;
            char number[16];
            snprintf(number, sizeof(number), "%d", n->number);
            add_text(rd, number, &up, p);
        } else if (xml_is(x, "mc:AlternateContent")) {
            /* the newer form (Choice); the Fallback says the same again */
            int d = x->depth, taken = 0;
            while (xml_child(x, d))
                if (!taken && xml_is(x, "mc:Choice")) {
                    taken = 1;
                    read_run_content(rd, x, p, look);
                }
        }
    }
}

/* The runs in a paragraph, and in what wraps runs. */
static void read_inline(struct reader *rd, struct xml *x, struct para *p, unsigned extra)
{
    int depth = x->depth;
    while (xml_child(x, depth)) {
        if (xml_is(x, "w:r")) {
            struct rlook look = p->base;
            look.flags |= extra;
            if (extra & RUN_LINK) {
                look.colour = 0x1a5fb4;
                look.flags |= RUN_UNDERLINE;
            }
            read_run_content(rd, x, p, &look);
        } else if (xml_is(x, "w:hyperlink")) {
            read_inline(rd, x, p, extra | RUN_LINK);
        } else if (xml_is(x, "w:ins") || xml_is(x, "w:moveTo") || xml_is(x, "w:smartTag") || xml_is(x, "w:sdt") ||
                   xml_is(x, "w:sdtContent") || xml_is(x, "w:fldSimple") || xml_is(x, "w:customXml") ||
                   xml_is(x, "w:dir") || xml_is(x, "w:bdo") || xml_is(x, "mc:AlternateContent") ||
                   xml_is(x, "mc:Choice")) {
            read_inline(rd, x, p, extra);
        } else if (xml_is(x, "m:oMath") || xml_is(x, "m:oMathPara")) {
            add_note_block(rd, &p->after, "An equation isn't shown here.");
        }
        /* w:del and w:moveFrom (tracked changes: text that's gone) are skipped */
    }
}

static void read_paragraph(struct reader *rd, struct xml *x, struct dx_blocks *to)
{
    struct para p = { .nrun = 0 };
    struct plook direct = { 0 };
    struct rlook mark = { 0 };
    char style_id[64] = { 0 };
    const struct style *style = rd->default_style >= 0 ? &rd->style[rd->default_style] : 0;
    int depth = x->depth, has_props = 0;

    /* <w:pPr> comes first, if at all: look at the first child before settling the style */
    struct xml back = *x;
    if (xml_child(x, depth) && xml_is(x, "w:pPr")) {
        read_ppr(x, &direct, style_id, sizeof(style_id), &mark);
        has_props = 1;
    }
    if (!has_props)
        *x = back;
    if (find_style(rd, style_id))
        style = find_style(rd, style_id);

    p.look = rd->pdefault;
    p.base = rd->rdefault;
    apply_style(rd, style, &p.look, &p.base);
    struct plook with_direct = p.look;
    pmerge(&with_direct, &direct);

    char label[24] = { 0 };
    if ((with_direct.has & P_NUM) && with_direct.num > 0) {
        struct plook indent = { 0 };
        list_item(rd, with_direct.num, with_direct.has & P_LEVEL ? with_direct.level : 0, label, sizeof(label),
                  &indent);
        pmerge(&p.look, &indent);           /* the list's indent over the style's, under the paragraph's own */
    }
    pmerge(&p.look, &direct);

    read_inline(rd, x, &p, 0);

    int first_run, nruns = keep_runs(rd, &p, &first_run);
    int only_after = !nruns && !label[0] && p.after.n;
    if (!only_after) {
        struct dx_block *b = add_block(rd, to, DX_PARA);
        if (b) {
            struct rlook size = p.base;
            rmerge(&size, &mark);
            b->first_run = first_run;
            b->nruns = nruns;
            b->align = p.look.has & P_ALIGN ? p.look.align : DX_LEFT;
            b->left = p.look.has & P_LEFT ? p.look.left : 0;
            b->first = p.look.has & P_FIRST ? p.look.first : 0;
            b->right = p.look.has & P_RIGHT ? p.look.right : 0;
            b->before = p.look.has & P_BEFORE ? p.look.before : 0;
            b->after = p.look.has & P_AFTER ? p.look.after : 0;
            b->spacing = p.look.has & P_SPACING ? p.look.spacing : 240;
            b->back = p.look.has & P_BACK ? p.look.back : DX_NO_COLOUR;
            b->half_points = size.half_points;
            memcpy(b->label, label, sizeof(label));
        }
    }
    if (p.after.n) {
        struct dx_block *v = grow(to->v, &to->cap, to->n + p.after.n, sizeof(*v));
        if (v) {
            to->v = v;
            memcpy(v + to->n, p.after.v, (size_t)p.after.n * sizeof(*v));
            to->n += p.after.n;
            free(p.after.v);
        } else {
            rd->failed = 1;
            free_blocks(&p.after, 1);
        }
    }
}

static void read_cell(struct reader *rd, struct xml *x, struct dx_cell *c)
{
    int depth = x->depth;
    while (xml_child(x, depth)) {
        if (xml_is(x, "w:tcPr")) {
            int d = x->depth;
            while (xml_child(x, d)) {
                char v[16];
                if (xml_is(x, "w:gridSpan")) {
                    c->span = clamp(xml_attr_num(x, "w:val", 1), 1, COL_LIMIT);
                } else if (xml_is(x, "w:vMerge")) {
                    xml_attr(x, "w:val", v, sizeof(v));
                    c->merged_up = strcmp(v, "restart") != 0;
                } else if (xml_is(x, "w:shd")) {
                    xml_attr(x, "w:fill", v, sizeof(v));
                    c->fill = hex_colour(v);
                }
            }
        } else if (xml_is(x, "w:p")) {
            read_paragraph(rd, x, &c->blocks);
        } else if (xml_is(x, "w:tbl")) {
            add_note_block(rd, &c->blocks, "A table inside a table isn't shown here.");
        } else if (xml_is(x, "w:sdt") || xml_is(x, "w:sdtContent")) {
            read_cell(rd, x, c);
        }
    }
}

static void read_row(struct reader *rd, struct xml *x, struct dx_row *row)
{
    int depth = x->depth, cap = row->ncells;
    while (xml_child(x, depth)) {
        if (xml_is(x, "w:tc") && row->ncells < COL_LIMIT && rd->d->nblocks < BLOCK_LIMIT) {
            struct dx_cell *v = grow(row->cell, &cap, row->ncells + 1, sizeof(*v));
            if (!v) {
                rd->failed = 1;
                return;
            }
            row->cell = v;
            struct dx_cell *c = &v[row->ncells++];
            memset(c, 0, sizeof(*c));
            c->span = 1;
            c->fill = DX_NO_COLOUR;
            rd->d->nblocks++;
            read_cell(rd, x, c);
        }
    }
}

static void read_table(struct reader *rd, struct xml *x, struct dx_blocks *to)
{
    struct dx_table *t = calloc(1, sizeof(*t));
    if (!t) {
        rd->failed = 1;
        return;
    }
    int depth = x->depth, cap_row = 0, cap_col = 0;
    rd->tables++;
    while (xml_child(x, depth)) {
        if (xml_is(x, "w:tblGrid")) {
            int d = x->depth;
            while (xml_child(x, d))
                if (xml_is(x, "w:gridCol") && t->ncols < COL_LIMIT) {
                    int *v = grow(t->col, &cap_col, t->ncols + 1, sizeof(*v));
                    if (!v)
                        break;
                    t->col = v;
                    t->col[t->ncols++] = clamp(xml_attr_num(x, "w:w", 1000), 1, 31680);
                }
        } else if (xml_is(x, "w:tr") && t->nrows < ROW_LIMIT) {
            struct dx_row *v = grow(t->row, &cap_row, t->nrows + 1, sizeof(*v));
            if (!v) {
                rd->failed = 1;
                break;
            }
            t->row = v;
            memset(&v[t->nrows], 0, sizeof(*v));
            read_row(rd, x, &t->row[t->nrows++]);
        }
    }
    rd->tables--;
    struct dx_block *b = add_block(rd, to, DX_TABLE);
    if (b) {
        b->table = t;
    } else {
        struct dx_block lone = { .kind = DX_TABLE, .table = t };
        struct dx_blocks one = { &lone, 1, 1 };
        free_blocks(&one, 0);
    }
}

/* Paragraphs and tables: the body, or a box's inside. */
static void read_blocks(struct reader *rd, struct xml *x, struct dx_blocks *to)
{
    int depth = x->depth;
    while (xml_child(x, depth) && !rd->failed) {
        if (xml_is(x, "w:p")) {
            read_paragraph(rd, x, to);
        } else if (xml_is(x, "w:tbl")) {
            if (rd->tables < TABLE_DEPTH)
                read_table(rd, x, to);
            else
                add_note_block(rd, to, "A table inside a table isn't shown here.");
        } else if (xml_is(x, "w:sdt") || xml_is(x, "w:sdtContent") || xml_is(x, "w:customXml") ||
                   xml_is(x, "w:ins")) {
            read_blocks(rd, x, to);
        } else if (xml_is(x, "w:altChunk")) {
            add_note_block(rd, to, "A part of this document isn't shown here.");
        }
    }
}

/* The footnotes the text pointed to, at the end, in its order. */
static void read_footnotes(struct reader *rd)
{
    struct xml x;
    int wanted = rd->nfootnote;
    uint8_t *data = wanted ? open_part(rd, "word/footnotes.xml", &x) : 0;
    if (!data)
        return;
    add_block(rd, &rd->d->body, DX_RULE);
    for (int k = 0; k < wanted && !rd->failed; k++) {
        struct xml look;
        xml_init(&look, data, (size_t)(x.end - (const char *)data));
        if (!xml_child(&look, 0))
            break;
        while (xml_child(&look, 1)) {
            if (!xml_is(&look, "w:footnote") || xml_attr_num(&look, "w:id", -2) != rd->footnote[k].id)
                continue;
            int from = rd->d->body.n;
            read_blocks(rd, &look, &rd->d->body);
            if (rd->d->body.n > from && rd->d->body.v[from].kind == DX_PARA) {
                struct dx_block *b = &rd->d->body.v[from];
                snprintf(b->label, sizeof(b->label), "%d.", rd->footnote[k].number);
                b->left = 500;
                b->first = -400;
            }
            break;
        }
    }
    free(data);
}

static void free_blocks(struct dx_blocks *list, int own)
{
    for (int i = 0; i < list->n; i++) {
        struct dx_table *t = list->v[i].kind == DX_TABLE ? list->v[i].table : 0;
        if (!t)
            continue;
        for (int r = 0; r < t->nrows; r++) {
            for (int c = 0; c < t->row[r].ncells; c++)
                free_blocks(&t->row[r].cell[c].blocks, 1);
            free(t->row[r].cell);
        }
        free(t->row);
        free(t->col);
        free(t);
    }
    if (own)
        free(list->v);
    list->n = 0;
}

void docx_close(struct docx *d)
{
    if (!d)
        return;
    free_blocks(&d->body, 1);
    free(d->text);
    free(d->run);
    free(d->image);
    free(d->file);
    free(d);
}

struct docx *docx_open(uint8_t *file, size_t len, const char **why)
{
    struct docx *d = calloc(1, sizeof(*d));
    struct reader *rd = calloc(1, sizeof(*rd));
    *why = "There isn't enough memory.";
    if (!d || !rd) {
        free(file);
        free(d);
        free(rd);
        return 0;
    }
    d->file = file;
    if (len >= 8 && !memcmp(file, "\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1", 8)) {
        *why = "This is an old Word file, or one locked with a password. LiteSuite can't open it.";
        goto fail;
    }
    if (zip_open(&d->zip, file, len)) {
        *why = "This Word document is damaged.";
        goto fail;
    }
    rd->d = d;
    rd->default_style = -1;
    rd->rdefault = (struct rlook){ R_SIZE, 0, 22, DX_NO_COLOUR, DX_NO_COLOUR };
    rd->rdefault.has = R_SIZE | R_COLOUR | R_BACK;

    struct xml x;
    uint8_t *doc = open_part(rd, "word/document.xml", &x);
    if (!doc) {
        *why = "This Word document is damaged.";
        goto fail;
    }
    read_styles(rd);
    read_numbering(rd);
    read_rels(rd);
    if (xml_child(&x, 0))
        while (xml_child(&x, 1))
            if (xml_is(&x, "w:body"))
                read_blocks(rd, &x, &d->body);
    int broken = x.broken;
    free(doc);
    if (!broken)
        read_footnotes(rd);
    int failed = rd->failed;
    free(rd->style);
    free(rd->abs);
    free(rd->list);
    free(rd->rel);
    free(rd);
    if (failed || broken) {
        *why = failed ? "There isn't enough memory." : "This Word document is damaged.";
        docx_close(d);
        return 0;
    }
    return d;
fail:
    free(rd);
    docx_close(d);
    return 0;
}

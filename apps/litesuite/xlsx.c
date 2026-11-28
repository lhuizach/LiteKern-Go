/* Reading, changing and writing a spreadsheet (xlsx.h). No calls to the system
 * here, so tests/litesuite checks it on its own, damaged files included. */
#include "xlsx.h"
#include "formula.h"
#include "xlfmt.h"
#include "xml.h"
#include "kernel/text.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PART_LIMIT (32u * 1024 * 1024)
#define SHEET_LIMIT 100
#define CELL_LIMIT 200000
#define ROW_LIMIT 100000
#define SHARED_LIMIT 200000             /* strings */
#define SHARED_FORMULA_LIMIT 20000
#define STYLE_LIMIT 8000
#define NUMFMT_LIMIT 500
#define RANGE_LIMIT 20000
#define UNDO_LIMIT 200

#define MAIN_NS "http://schemas.openxmlformats.org/spreadsheetml/2006/main"
#define R_NS "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
#define HEAD "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"

static const char DAMAGED[] = "It looks damaged.";
static const char NO_MEMORY[] = "There isn't enough memory.";
static const char TOO_BIG[] = "It's too big: LiteSuite opens spreadsheets up to 200,000 cells.";

/* --- text being built ----------------------------------------------------------------- */

struct str {
    char *v;
    size_t n, cap;
    int failed;
};

static void add_n(struct str *s, const char *p, size_t n)
{
    if (s->failed)
        return;
    if (n > SIZE_MAX / 4) {
        s->failed = 1;
        return;
    }
    if (s->n + n + 1 > s->cap) {
        size_t cap = (s->n + n) * 2 + 128;
        char *v = realloc(s->v, cap);
        if (!v) {
            s->failed = 1;
            return;
        }
        s->v = v;
        s->cap = cap;
    }
    if (n)
        memcpy(s->v + s->n, p, n);
    s->n += n;
    s->v[s->n] = 0;
}

static void add(struct str *s, const char *p) { add_n(s, p, strlen(p)); }

static void add_long(struct str *s, long v)
{
    char t[32];
    snprintf(t, sizeof(t), "%ld", v);
    add(s, t);
}

/* The string, or NULL if memory ran out. */
static char *done_str(struct str *s)
{
    add_n(s, "", 0);
    if (s->failed) {
        free(s->v);
        return 0;
    }
    return s->v;
}

static int hex(int c)
{
    return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1;
}

/* "_x000D_" is how a spreadsheet writes a character XML can't hold. */
static long escaped_at(const char *p, size_t left)
{
    if (left < 7 || p[0] != '_' || p[1] != 'x' || p[6] != '_')
        return -1;
    long v = 0;
    for (int i = 2; i < 6; i++) {
        int h = hex((unsigned char)p[i]);
        if (h < 0)
            return -1;
        v = v * 16 + h;
    }
    return v;
}

/* Into XML: as text, or an attribute's value. */
static void add_xml(struct str *s, const char *p)
{
    size_t n = strlen(p);
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)p[i];
        if (c == '&') {
            add(s, "&amp;");
        } else if (c == '<') {
            add(s, "&lt;");
        } else if (c == '>') {
            add(s, "&gt;");
        } else if (c == '"') {
            add(s, "&quot;");
        } else if (c == '\r') {
            add(s, "_x000D_");
        } else if (c == '_' && escaped_at(p + i, n - i) >= 0) {
            add(s, "_x005F_");              /* it only looks like one */
        } else if (c < 32 && c != '\n' && c != '\t') {
            char t[8];
            snprintf(t, sizeof(t), "_x%04X_", c);
            add(s, t);
        } else {
            add_n(s, p + i, 1);
        }
    }
}

/* Written XML text, its &...; decoded, onto s. */
static void add_decoded(struct str *s, struct xml_slice t, int cdata)
{
    int at = 0;
    uint32_t cp;
    while (!s->failed && xml_char(t, &at, cdata, &cp)) {
        char u[8];
        add_n(s, u, (size_t)text_utf8_put(cp, u));
        if (s->n > 4 * XL_TEXT_MAX)
            s->failed = 1;
    }
}

/* ... and its _x000D_s, in place. */
static void unescape(char *s)
{
    size_t n = strlen(s), to = 0;
    for (size_t i = 0; i < n;) {
        long v = escaped_at(s + i, n - i);
        if (v > 0 && !(v >= 0xd800 && v < 0xe000)) {
            to += (size_t)text_utf8_put((uint32_t)v, s + to);
            i += 7;
        } else {
            s[to++] = s[i++];
        }
    }
    s[to] = 0;
}

/* --- XML, whatever its prefix --------------------------------------------------------- */

static int is(const struct xml *x, const char *name)
{
    const char *p = x->name.p;
    int n = x->name.n;
    const char *colon = memchr(p, ':', (size_t)n);
    if (colon) {
        n -= (int)(colon - p) + 1;
        p = colon + 1;
    }
    return (int)strlen(name) == n && !memcmp(p, name, (size_t)n);
}

/* Reads to the root element; 0 if it's `name`. */
static int root(struct xml *x, const char *data, size_t len, const char *name)
{
    xml_init(x, data, len);
    enum xml_kind k;
    while ((k = xml_next(x)) == XML_TEXT) {
    }
    return k == XML_START && is(x, name) ? 0 : -1;
}

static uint32_t start_of(const struct xml *x, const char *base)
{
    return (uint32_t)(x->name.p - 1 - base);
}

/* The text inside the element just started, onto s; the element is read to its end. */
static void content(struct xml *x, struct str *s)
{
    int depth = x->depth;
    for (;;) {
        enum xml_kind k = xml_next(x);
        if (k == XML_EOF || k == XML_ERROR || (k == XML_END && x->depth < depth))
            return;
        if (k == XML_TEXT && x->depth == depth)
            add_decoded(s, x->text, x->cdata);
    }
}

static void skip(struct xml *x)
{
    int depth = x->depth;
    for (;;) {
        enum xml_kind k = xml_next(x);
        if (k == XML_EOF || k == XML_ERROR || (k == XML_END && x->depth < depth))
            return;
    }
}

/* The words of a string item (<si> or <is>): its <t>s, but not how Japanese is read. */
static void string_item(struct xml *x, struct str *s)
{
    int depth = x->depth;
    while (xml_child(x, depth)) {
        if (is(x, "t")) {
            content(x, s);
        } else if (is(x, "r")) {
            int run = x->depth;
            while (xml_child(x, run))
                if (is(x, "t"))
                    content(x, s);
        }
    }
}

/* --- cells ---------------------------------------------------------------------------- */

void xl_column_name(int col, char *out)
{
    char back[8];
    int n = 0;
    for (long c = col + 1; c > 0 && n < 7; c = (c - 1) / 26)
        back[n++] = (char)('A' + (c - 1) % 26);
    for (int i = 0; i < n; i++)
        out[i] = back[n - 1 - i];
    out[n] = 0;
}

/* "B3" (a $ allowed) at s: how many bytes, or 0. */
static int cell_ref(const char *s, int *row, int *col)
{
    const char *p = s;
    long r = 0;
    int c = 0, nc = 0, nr = 0;
    if (*p == '$')
        p++;
    while ((*p | 32) >= 'a' && (*p | 32) <= 'z' && nc < 4)
        c = c * 26 + ((*p++ | 32) - 'a' + 1), nc++;
    if (*p == '$')
        p++;
    while (*p >= '0' && *p <= '9' && nr < 8)
        r = r * 10 + (*p++ - '0'), nr++;
    if (!nc || nc > 3 || c > XL_MAX_COLS || !nr || r < 1 || r > XL_MAX_ROWS)
        return 0;
    *row = (int)r - 1;
    *col = c - 1;
    return (int)(p - s);
}

static int range_ref(const char *s, struct xl_range *out)
{
    int n = cell_ref(s, &out->r0, &out->c0);
    if (!n)
        return -1;
    out->r1 = out->r0;
    out->c1 = out->c0;
    if (s[n] == ':' && !cell_ref(s + n + 1, &out->r1, &out->c1))
        return -1;
    if (out->r1 < out->r0 || out->c1 < out->c0)
        return -1;
    return 0;
}

static int in_range(const struct xl_range *r, int row, int col)
{
    return row >= r->r0 && row <= r->r1 && col >= r->c0 && col <= r->c1;
}

static int add_range(struct xl_range **list, int *n, const struct xl_range *r)
{
    if (*n >= RANGE_LIMIT)
        return 0;
    if (!(*n & (*n - 1))) {             /* room doubles: at 0, 1, 2, 4... */
        struct xl_range *v = realloc(*list, (size_t)(*n ? *n * 2 : 1) * sizeof(*v));
        if (!v)
            return -1;
        *list = v;
    }
    (*list)[(*n)++] = *r;
    return 0;
}

/* Where row `row` is in the sheet's list, or would go. */
static int row_at(const struct xl_sheet *s, int row)
{
    int lo = 0, hi = s->nrow;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (s->row[mid].row < row)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo;
}

static int col_at(const struct xl_row *r, int col)
{
    int lo = 0, hi = r->n;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (r->cell[mid]->col < col)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo;
}

struct xl_cell *xl_get(const struct xl_sheet *s, int row, int col)
{
    int i = row_at(s, row);
    if (i >= s->nrow || s->row[i].row != row)
        return 0;
    int k = col_at(&s->row[i], col);
    return k < s->row[i].n && s->row[i].cell[k]->col == col ? s->row[i].cell[k] : 0;
}

static struct xl_row *make_row(struct xl_sheet *s, int row)
{
    int i = row_at(s, row);
    if (i < s->nrow && s->row[i].row == row)
        return &s->row[i];
    if (s->nrow == s->cap_row) {
        int cap = s->cap_row * 2 + 32;
        struct xl_row *v = realloc(s->row, (size_t)cap * sizeof(*v));
        if (!v)
            return 0;
        s->row = v;
        s->cap_row = cap;
    }
    memmove(s->row + i + 1, s->row + i, (size_t)(s->nrow - i) * sizeof(*s->row));
    s->nrow++;
    s->row[i] = (struct xl_row){ .row = row };
    return &s->row[i];
}

/* The cell there, made (empty) if there's none. NULL without memory. */
static struct xl_cell *make_cell(struct xl_book *b, struct xl_sheet *s, int row, int col)
{
    struct xl_row *r = make_row(s, row);
    if (!r)
        return 0;
    int k = col_at(r, col);
    if (k < r->n && r->cell[k]->col == col)
        return r->cell[k];
    if (r->n == r->cap) {
        int cap = r->cap * 2 + 8;
        struct xl_cell **v = realloc(r->cell, (size_t)cap * sizeof(*v));
        if (!v)
            return 0;
        r->cell = v;
        r->cap = cap;
    }
    struct xl_cell *c = calloc(1, sizeof(*c));
    if (!c)
        return 0;
    c->row = row;
    c->col = col;
    c->shared = -1;
    memmove(r->cell + k + 1, r->cell + k, (size_t)(r->n - k) * sizeof(*r->cell));
    r->cell[k] = c;
    r->n++;
    b->cells++;
    if (row >= s->rows)
        s->rows = row + 1;
    if (col >= s->columns)
        s->columns = col + 1;
    return c;
}

void xl_anchor(const struct xl_sheet *s, int *row, int *col, struct xl_range *covers)
{
    for (int i = 0; i < s->nmerge; i++)
        if (in_range(&s->merge[i], *row, *col)) {
            if (covers)
                *covers = s->merge[i];
            *row = s->merge[i].r0;
            *col = s->merge[i].c0;
            return;
        }
    if (covers)
        *covers = (struct xl_range){ *row, *col, *row, *col };
}

static void value_free(struct xl_value *v)
{
    free(v->str);
    *v = (struct xl_value){ 0 };
}

static int value_copy(struct xl_value *to, const struct xl_value *from)
{
    *to = *from;
    if (from->str && !(to->str = strdup(from->str))) {
        *to = (struct xl_value){ 0 };
        return -1;
    }
    return 0;
}

static int value_same(const struct xl_value *a, const struct xl_value *b)
{
    if (a->type != b->type)
        return 0;
    if (a->type == XL_STRING || a->type == XL_ERROR)
        return !strcmp(a->str ? a->str : "", b->str ? b->str : "");
    if (a->type == XL_EMPTY)
        return 1;
    return a->num == b->num || fabs(a->num - b->num) <= 1e-12 * fabs(a->num);
}

static void content_free(struct xl_content *c)
{
    free(c->formula);
    value_free(&c->value);
    *c = (struct xl_content){ 0 };
}

static int content_copy(struct xl_content *to, const struct xl_content *from)
{
    *to = (struct xl_content){ .style = from->style };
    if (from->formula && !(to->formula = strdup(from->formula)))
        return -1;
    if (value_copy(&to->value, &from->value)) {
        content_free(to);
        return -1;
    }
    return 0;
}

/* Was the same thing put in? A formula's answer doesn't count. */
static int content_same(const struct xl_content *a, const struct xl_content *b)
{
    if (a->style != b->style || !a->formula != !b->formula)
        return 0;
    return a->formula ? !strcmp(a->formula, b->formula) : value_same(&a->value, &b->value) &&
           (a->value.type != XL_NUMBER || a->value.num == b->value.num);
}

/* --- working formulas out ------------------------------------------------------------- */

static int opening, rings_found, no_memory;

static void put_value(struct xl_value *to, const struct xl_value *from)
{
    struct xl_value copy;
    if (value_copy(&copy, from)) {
        no_memory = 1;
        return;
    }
    value_free(to);
    *to = copy;
}

static void answered(struct xl_cell *c, struct xl_value *answer, int circular)
{
    rings_found += circular;
    if (c->was) {                       /* typed in here */
        if (answer) {
            value_free(&c->now.value);
            c->now.value = *answer;
        }
        return;
    }
    if (opening) {
        c->flags &= (uint8_t)~(XL_CANT | XL_MOVED);
        if (!answer) {
            c->flags |= XL_CANT;
        } else {
            value_free(&c->first);
            c->first = *answer;
            if (c->flags & XL_NOVALUE)
                put_value(&c->now.value, &c->first);
        }
        return;
    }
    if ((c->flags & XL_CANT) || !answer || value_same(answer, &c->first)) {
        c->flags &= (uint8_t)~XL_MOVED;
        put_value(&c->now.value, c->flags & XL_NOVALUE && !(c->flags & XL_CANT) ? &c->first : &c->filed);
        if (answer)
            value_free(answer);
        return;
    }
    c->flags |= XL_MOVED;
    value_free(&c->now.value);
    c->now.value = *answer;
}

static int work_out(struct xl_book *b, void (*busy)(void))
{
    rings_found = no_memory = 0;
    if (fm_all(b, answered, busy) || no_memory)
        return -1;
    b->rings = rings_found;
    return 0;
}

/* --- reading: styles ------------------------------------------------------------------ */

static uint32_t argb(const char *s)
{
    size_t n = strlen(s);
    if (n != 8 && n != 6)
        return XL_NO_COLOUR;
    uint32_t v = 0;
    for (size_t i = n - 6; i < n; i++) {
        int h = hex((unsigned char)s[i]);
        if (h < 0)
            return XL_NO_COLOUR;
        v = v << 4 | (uint32_t)h;
    }
    return v;
}

struct font {
    uint32_t colour;
    uint8_t bold;
};

#define FONT_LIMIT 2000

static const char *read_styles(struct xl_book *b)
{
    struct xml x;
    if (!b->styles_xml || root(&x, b->styles_xml, b->styles_len, "styleSheet"))
        return 0;
    struct font *font = calloc(FONT_LIMIT, sizeof(*font));
    uint32_t *fill = calloc(FONT_LIMIT, sizeof(*fill));
    int nfont = 0, nfill = 0;
    const char *why = font && fill ? 0 : NO_MEMORY;
    int top = x.depth;
    while (!why && xml_child(&x, top)) {
        int part = x.depth;
        if (is(&x, "numFmts")) {
            while (!why && xml_child(&x, part)) {
                if (!is(&x, "numFmt") || b->nnumfmt >= NUMFMT_LIMIT)
                    continue;
                struct xl_numfmt *n = realloc(b->numfmt, (size_t)(b->nnumfmt + 1) * sizeof(*n));
                if (!n) {
                    why = NO_MEMORY;
                    break;
                }
                b->numfmt = n;
                n[b->nnumfmt].id = (int)xml_attr_num(&x, "numFmtId", 0);
                if (xml_attr(&x, "formatCode", n[b->nnumfmt].code, sizeof(n->code)))
                    b->nnumfmt++;
            }
        } else if (is(&x, "fonts")) {
            while (xml_child(&x, part)) {
                if (!is(&x, "font") || nfont >= FONT_LIMIT)
                    continue;
                struct font f = { XL_NO_COLOUR, 0 };
                int depth = x.depth;
                while (xml_child(&x, depth)) {
                    char v[16];
                    if (is(&x, "b")) {
                        f.bold = !xml_attr(&x, "val", v, sizeof(v)) || (strcmp(v, "0") && strcmp(v, "false"));
                    } else if (is(&x, "color") && xml_attr(&x, "rgb", v, sizeof(v))) {
                        f.colour = argb(v);
                    }
                }
                font[nfont++] = f;
            }
        } else if (is(&x, "fills")) {
            while (xml_child(&x, part)) {
                if (!is(&x, "fill") || nfill >= FONT_LIMIT)
                    continue;
                uint32_t colour = XL_NO_COLOUR;
                int depth = x.depth;
                while (xml_child(&x, depth)) {
                    char v[16] = "";
                    if (!is(&x, "patternFill"))
                        continue;
                    int solid = xml_attr(&x, "patternType", v, sizeof(v)) && !strcmp(v, "solid");
                    int pattern = x.depth;
                    while (xml_child(&x, pattern))
                        if (solid && is(&x, "fgColor") && xml_attr(&x, "rgb", v, sizeof(v)))
                            colour = argb(v);
                }
                fill[nfill++] = colour;
            }
        } else if (is(&x, "cellXfs")) {
            while (!why && xml_child(&x, part)) {
                if (!is(&x, "xf"))
                    continue;
                if (b->nstyle >= STYLE_LIMIT)
                    break;
                struct xl_style *s = realloc(b->style, (size_t)(b->nstyle + 1) * sizeof(*s));
                if (!s) {
                    why = NO_MEMORY;
                    break;
                }
                b->style = s;
                s += b->nstyle++;
                *s = (struct xl_style){ .colour = XL_NO_COLOUR, .fill = XL_NO_COLOUR };
                s->numfmt = (int)xml_attr_num(&x, "numFmtId", 0);
                long f = xml_attr_num(&x, "fontId", 0), l = xml_attr_num(&x, "fillId", 0);
                if (f >= 0 && f < nfont) {
                    s->bold = font[f].bold;
                    s->colour = font[f].colour;
                }
                if (l >= 0 && l < nfill)
                    s->fill = fill[l];
                int depth = x.depth;
                while (xml_child(&x, depth)) {
                    char v[24];
                    if (is(&x, "alignment") && xml_attr(&x, "horizontal", v, sizeof(v)))
                        s->align = !strcmp(v, "left") ? 1 : !strcmp(v, "center") || !strcmp(v, "centerContinuous") ? 2
                                 : !strcmp(v, "right") ? 3 : 0;
                }
            }
        }
    }
    b->file_styles = b->nstyle;
    free(font);
    free(fill);
    return why;
}

static const char *format_code(const struct xl_book *b, int style)
{
    if (style < 0 || style >= b->nstyle)
        return 0;
    int id = b->style[style].numfmt;
    for (int i = 0; i < b->nnumfmt; i++)
        if (b->numfmt[i].id == id)
            return b->numfmt[i].code;
    return xlfmt_builtin(id);
}

/* --- reading: a sheet ----------------------------------------------------------------- */

struct strings {
    char **v;
    int n;
};

struct sheet_reader {
    struct xl_book *b;
    struct xl_sheet *s;
    const struct strings *shared;
    const char *why;
};

static void read_cell(struct sheet_reader *rd, struct xml *x, int row, int *next_col, int *last_col)
{
    struct xl_sheet *s = rd->s;
    char ref[24], type[16] = "n";
    uint32_t from = start_of(x, s->xml);
    int r = row, col = *next_col;
    if (xml_attr(x, "r", ref, sizeof(ref))) {
        if (!cell_ref(ref, &r, &col) || r != row)
            col = *next_col, s->implicit = 1;
    } else {
        s->implicit = 1;
    }
    if (col <= *last_col)
        s->implicit = 1;
    *last_col = col;
    *next_col = col + 1;
    if (col >= XL_MAX_COLS) {
        skip(x);
        return;
    }
    long style = xml_attr_num(x, "s", 0);
    xml_attr(x, "t", type, sizeof(type));

    struct str v = { 0 }, f = { 0 }, inline_text = { 0 };
    int has_v = 0, has_f = 0, has_is = 0;
    char f_type[16] = "", f_ref[48] = "";
    long si = -1;
    uint32_t f_from = 0, f_to = 0;
    int depth = x->depth;
    while (xml_child(x, depth)) {
        if (is(x, "v")) {
            has_v = 1;
            content(x, &v);
        } else if (is(x, "f")) {
            has_f = 1;
            f_from = start_of(x, s->xml);
            xml_attr(x, "t", f_type, sizeof(f_type));
            xml_attr(x, "ref", f_ref, sizeof(f_ref));
            si = xml_attr_num(x, "si", -1);
            content(x, &f);
            f_to = (uint32_t)(x->p - s->xml);
        } else if (is(x, "is")) {
            has_is = 1;
            string_item(x, &inline_text);
        }
    }
    if (rd->b->cells >= CELL_LIMIT) {
        rd->why = TOO_BIG;
        goto out;
    }
    if (xl_get(s, row, col))
        goto out;                       /* said twice: the first one stands */
    struct xl_cell *c = make_cell(rd->b, s, row, col);
    if (!c) {
        rd->why = NO_MEMORY;
        goto out;
    }
    c->from = from;
    c->to = (uint32_t)(x->p - s->xml);
    c->now.style = (uint16_t)(style >= 0 && style < rd->b->nstyle ? style : 0);

    /* what it holds */
    struct xl_value *val = &c->now.value;
    if (!strcmp(type, "inlineStr") && has_is) {
        val->type = XL_STRING;
        val->str = done_str(&inline_text);
        inline_text = (struct str){ 0 };
        if (val->str)
            unescape(val->str);
    } else if (has_v && !strcmp(type, "s")) {
        char *text = done_str(&v);
        long i = text ? strtol(text, 0, 10) : -1;
        v = (struct str){ 0 };
        free(text);
        val->type = XL_STRING;
        val->str = strdup(i >= 0 && i < rd->shared->n && rd->shared->v[i] ? rd->shared->v[i] : "");
    } else if (has_v && (!strcmp(type, "str") || !strcmp(type, "e") || !strcmp(type, "d"))) {
        val->type = type[0] == 'e' ? XL_ERROR : XL_STRING;
        val->str = done_str(&v);
        v = (struct str){ 0 };
        if (val->str)
            unescape(val->str);
    } else if (has_v) {
        char *text = done_str(&v), *end = 0;
        v = (struct str){ 0 };
        double d = text ? strtod(text, &end) : 0;
        if (text && end != text && isfinite(d)) {
            val->type = !strcmp(type, "b") ? XL_BOOL : XL_NUMBER;
            val->num = val->type == XL_BOOL ? d != 0 : d;
        }
        free(text);
    }
    if ((val->type == XL_STRING || val->type == XL_ERROR) && !val->str) {
        val->type = XL_EMPTY;
        rd->why = NO_MEMORY;
    }

    if (has_f) {
        char *text = done_str(&f);
        f = (struct str){ 0 };
        if (!text) {
            rd->why = NO_MEMORY;
            goto out;
        }
        c->f_from = f_from;
        c->f_to = f_to;
        struct xl_range range;
        int is_array = !strcmp(f_type, "array") || !strcmp(f_type, "dataTable");
        if (is_array && !range_ref(f_ref, &range)) {
            if (add_range(&s->lock, &s->nlock, &range))
                rd->why = NO_MEMORY;
        }
        if (is_array)
            c->flags |= XL_LOCKED;
        if (!strcmp(f_type, "shared") && si >= 0 && si < SHARED_FORMULA_LIMIT) {
            c->shared = (int32_t)si;
            if (*text) {
                if (si >= s->nmaster) {
                    int n = (int)si + 64;
                    struct xl_cell **m = realloc(s->master, (size_t)n * sizeof(*m));
                    if (!m) {
                        rd->why = NO_MEMORY;
                        free(text);
                        goto out;
                    }
                    memset(m + s->nmaster, 0, (size_t)(n - s->nmaster) * sizeof(*m));
                    s->master = m;
                    s->nmaster = n;
                }
                if (!s->master[si]) {
                    s->master[si] = c;
                    c->flags |= XL_MASTER;
                }
            }
        }
        if (*text || c->shared >= 0 || is_array) {
            c->now.formula = text;
            rd->b->formulas_in_file++;
            if (!has_v && !has_is)
                c->flags |= XL_NOVALUE;
        } else {
            free(text);
        }
    }
out:
    free(v.v);
    free(f.v);
    free(inline_text.v);
}

static void read_sheet(struct sheet_reader *rd, void (*busy)(void))
{
    struct xl_sheet *s = rd->s;
    struct xml x;
    if (root(&x, s->xml, s->len, "worksheet")) {
        rd->why = DAMAGED;
        return;
    }
    s->default_width = 0;
    int top = x.depth, next_row = 0, last_row = -1, rows = 0;
    while (!rd->why && xml_child(&x, top)) {
        int part = x.depth;
        if (is(&x, "sheetFormatPr")) {
            char v[24];
            if (xml_attr(&x, "defaultColWidth", v, sizeof(v)))
                s->default_width = (float)strtod(v, 0);
        } else if (is(&x, "cols")) {
            while (xml_child(&x, part)) {
                long lo = xml_attr_num(&x, "min", 0), hi = xml_attr_num(&x, "max", 0);
                if (!is(&x, "col") || lo < 1 || hi < lo || lo > XL_MAX_COLS || s->ncols >= 2000)
                    continue;
                struct xl_cols *v = realloc(s->cols, (size_t)(s->ncols + 1) * sizeof(*v));
                if (!v) {
                    rd->why = NO_MEMORY;
                    break;
                }
                s->cols = v;
                char w[24] = "", h[8] = "";
                xml_attr(&x, "width", w, sizeof(w));
                xml_attr(&x, "hidden", h, sizeof(h));
                double width = strtod(w, 0);
                v[s->ncols++] = (struct xl_cols){ (int)lo - 1, (int)(hi > XL_MAX_COLS ? XL_MAX_COLS : hi) - 1,
                                                  width > 0 && width < 256 ? (float)width : 0,
                                                  h[0] == '1' || h[0] == 't' };
            }
        } else if (is(&x, "sheetData")) {
            while (!rd->why && xml_child(&x, part)) {
                if (!is(&x, "row"))
                    continue;
                if (busy && !(++rows & 511))
                    busy();
                uint32_t from = start_of(&x, s->xml);
                char ref[24];
                int said = xml_attr(&x, "r", ref, sizeof(ref));
                long n = said ? strtol(ref, 0, 10) - 1 : next_row;
                if (!said || n < 0 || n >= XL_MAX_ROWS)
                    s->implicit = 1, n = n < 0 || n >= XL_MAX_ROWS ? next_row : n;
                if (n <= last_row)
                    s->implicit = 1;
                if (n >= XL_MAX_ROWS)
                    continue;
                last_row = (int)n;
                next_row = (int)n + 1;
                if (s->nrow >= ROW_LIMIT) {
                    rd->why = TOO_BIG;
                    break;
                }
                int depth = x.depth, next_col = 0, last_col = -1;
                struct xl_row *row = make_row(s, (int)n);
                if (!row) {
                    rd->why = NO_MEMORY;
                    break;
                }
                if (row->to) {                  /* a row twice over: we couldn't write it back */
                    rd->why = DAMAGED;
                    break;
                }
                row->from = from;
                while (!rd->why && xml_child(&x, depth))
                    if (is(&x, "c"))
                        read_cell(rd, &x, (int)n, &next_col, &last_col);
                s->row[row_at(s, (int)n)].to = (uint32_t)(x.p - s->xml);
            }
        } else if (is(&x, "mergeCells")) {
            while (!rd->why && xml_child(&x, part)) {
                char ref[48];
                struct xl_range r;
                if (is(&x, "mergeCell") && xml_attr(&x, "ref", ref, sizeof(ref)) && !range_ref(ref, &r))
                    if (add_range(&s->merge, &s->nmerge, &r))
                        rd->why = NO_MEMORY;
            }
        } else if (is(&x, "drawing")) {
            s->has_drawing = 1;
        }
    }
    if (!rd->why && x.broken)
        rd->why = DAMAGED;
    if (rd->why)
        return;
    /* the shared formulas' other cells: the first one's, moved */
    for (int i = 0; i < s->nrow; i++)
        for (int k = 0; k < s->row[i].n; k++) {
            struct xl_cell *c = s->row[i].cell[k];
            if (c->shared < 0 || (c->flags & XL_MASTER) || !c->now.formula || *c->now.formula)
                continue;
            struct xl_cell *m = c->shared < s->nmaster ? s->master[c->shared] : 0;
            char *text = 0;
            if (m)
                text = fm_shift(m->now.formula, c->row - m->row, c->col - m->col);
            if (!text)
                text = strdup("#REF!");
            if (!text) {
                rd->why = NO_MEMORY;
                return;
            }
            free(c->now.formula);
            c->now.formula = text;
        }
}

/* --- reading: the workbook ------------------------------------------------------------ */

struct rel {
    char id[40], type[24], target[200];
};

#define RELS 400

/* A relationship's target as a name in the zip, from the folder `dir` ("xl/"). */
static void target_name(const char *dir, const char *target, char *out, size_t room)
{
    if (target[0] == '/')
        snprintf(out, room, "%s", target + 1);
    else
        snprintf(out, room, "%.60s%.138s", dir, target);   /* parts' names are short */
}

static int read_rels(const struct zip *z, const char *part, struct rel *rel, int max)
{
    size_t len = 0;
    char *data = (char *)zip_read(z, part, PART_LIMIT, &len);
    int n = 0;
    struct xml x;
    if (data && !root(&x, data, len, "Relationships")) {
        int top = x.depth;
        while (n < max && xml_child(&x, top)) {
            char type[200] = "";
            if (!is(&x, "Relationship") || !xml_attr(&x, "Id", rel[n].id, sizeof(rel[n].id)) ||
                !xml_attr(&x, "Target", rel[n].target, sizeof(rel[n].target)))
                continue;
            xml_attr(&x, "Type", type, sizeof(type));
            const char *slash = strrchr(type, '/');
            snprintf(rel[n].type, sizeof(rel[n].type), "%.*s", (int)sizeof(rel[n].type) - 1, slash ? slash + 1 : type);
            n++;
        }
    }
    free(data);
    return n;
}

static void read_shared(struct xl_book *b, const char *part, struct strings *out, const char **why,
                        void (*busy)(void))
{
    size_t len = 0;
    char *data = (char *)zip_read(&b->zip, part, PART_LIMIT, &len);
    struct xml x;
    if (!data || root(&x, data, len, "sst")) {
        free(data);
        return;
    }
    int top = x.depth, cap = 0;
    while (!*why && xml_child(&x, top)) {
        if (!is(&x, "si"))
            continue;
        if (out->n >= SHARED_LIMIT) {
            *why = TOO_BIG;
            break;
        }
        if (out->n == cap) {
            cap = cap * 2 + 256;
            char **v = realloc(out->v, (size_t)cap * sizeof(*v));
            if (!v) {
                *why = NO_MEMORY;
                break;
            }
            out->v = v;
        }
        struct str s = { 0 };
        string_item(&x, &s);
        char *t = done_str(&s);
        if (t)
            unescape(t);
        out->v[out->n++] = t;
        if (busy && !(out->n & 1023))
            busy();
    }
    free(data);
}

/* The folder a part is in, with its '/'. */
static void folder_of(const char *part, char *out, size_t room)
{
    const char *slash = strrchr(part, '/');
    snprintf(out, room, "%.*s", slash ? (int)(slash - part) + 1 : 0, part);
}

static void rels_of(const char *part, char *out, size_t room)
{
    const char *slash = strrchr(part, '/');
    snprintf(out, room, "%.*s_rels/%s.rels", slash ? (int)(slash - part) + 1 : 0, part, slash ? slash + 1 : part);
}

static void workbook_part(const struct zip *z, char *out, size_t room)
{
    struct rel *rel = calloc(16, sizeof(*rel));
    snprintf(out, room, "xl/workbook.xml");
    int n = rel ? read_rels(z, "_rels/.rels", rel, 16) : 0;
    for (int i = 0; i < n; i++)
        if (!strcmp(rel[i].type, "officeDocument"))
            target_name("", rel[i].target, out, room);
    free(rel);
}

struct xl_book *xl_open(uint8_t *file, size_t len, const char **why, void (*busy)(void))
{
    struct xl_book *b = calloc(1, sizeof(*b));
    struct strings shared = { 0, 0 };
    struct rel *rel = calloc(RELS, sizeof(*rel));
    char *book = 0;
    *why = 0;
    if (!b || !rel) {
        *why = NO_MEMORY;
        free(file);
        goto out;
    }
    b->file = file;
    if (zip_open(&b->zip, file, len)) {
        *why = "It isn't an Excel file, or it's damaged or has a password.";
        goto out;
    }
    char part[200], dir[200], rels[240];
    workbook_part(&b->zip, part, sizeof(part));
    size_t blen = 0;
    book = (char *)zip_read(&b->zip, part, PART_LIMIT, &blen);
    if (!book) {
        *why = "It isn't an Excel spreadsheet, or it's damaged.";
        goto out;
    }
    folder_of(part, dir, sizeof(dir));
    rels_of(part, rels, sizeof(rels));
    int nrel = read_rels(&b->zip, rels, rel, RELS);

    for (int i = 0; i < nrel; i++) {
        char name[200];
        target_name(dir, rel[i].target, name, sizeof(name));
        if (!strcmp(rel[i].type, "sharedStrings")) {
            read_shared(b, name, &shared, why, busy);
        } else if (!strcmp(rel[i].type, "styles") && !b->styles_xml) {
            b->styles_xml = (char *)zip_read(&b->zip, name, PART_LIMIT, &b->styles_len);
        }
    }
    if (!*why)
        *why = read_styles(b);
    if (!b->nstyle && !*why) {          /* none: the usual one */
        if ((b->style = calloc(1, sizeof(*b->style)))) {
            b->style[0].colour = b->style[0].fill = XL_NO_COLOUR;
            b->nstyle = 1;
        } else {
            *why = NO_MEMORY;
        }
    }

    struct xml x;
    if (!*why && root(&x, book, blen, "workbook"))
        *why = DAMAGED;
    if (*why)
        goto out;
    int top = x.depth;
    while (!*why && xml_child(&x, top)) {
        int section = x.depth;
        char v[16];
        if (is(&x, "workbookPr")) {
            if (xml_attr(&x, "date1904", v, sizeof(v)))
                b->date1904 = v[0] == '1' || v[0] == 't';
        } else if (is(&x, "bookViews")) {
            while (xml_child(&x, section))
                if (is(&x, "workbookView"))
                    b->active = (int)xml_attr_num(&x, "activeTab", 0);
        } else if (is(&x, "sheets")) {
            while (!*why && xml_child(&x, section)) {
                if (!is(&x, "sheet"))
                    continue;
                if (b->nsheet >= SHEET_LIMIT) {
                    *why = "It has too many sheets.";
                    break;
                }
                /* r:id, whatever the r is called */
                char id[40] = "", name[128] = "", state[16] = "";
                for (int i = 0; i < x.nattr; i++) {
                    const char *a = x.attr[i].p;
                    int n = x.attr[i].n;
                    if (n > 3 && !memcmp(a + n - 3, ":id", 3))
                        snprintf(id, sizeof(id), "%.*s", x.value[i].n, x.value[i].p);
                }
                xml_attr(&x, "name", name, sizeof(name));
                xml_attr(&x, "state", state, sizeof(state));
                const struct rel *r = 0;
                for (int i = 0; i < nrel; i++)
                    if (!strcmp(rel[i].id, id) && !strcmp(rel[i].type, "worksheet"))
                        r = &rel[i];
                if (!r)
                    continue;           /* a chart's own sheet, say */
                struct xl_sheet *s = realloc(b->sheet, (size_t)(b->nsheet + 1) * sizeof(*s));
                if (!s) {
                    *why = NO_MEMORY;
                    break;
                }
                b->sheet = s;
                s += b->nsheet++;
                memset(s, 0, sizeof(*s));
                snprintf(s->name, sizeof(s->name), "%s", name);
                s->hidden = state[0] != 0 && strcmp(state, "visible");
                target_name(dir, r->target, s->part, sizeof(s->part));
            }
        }
    }
    if (!*why && !b->nsheet)
        *why = "There's no sheet in it.";
    for (int i = 0; i < b->nsheet && !*why; i++) {
        struct xl_sheet *s = &b->sheet[i];
        s->xml = (char *)zip_read(&b->zip, s->part, PART_LIMIT, &s->len);
        if (!s->xml) {
            *why = DAMAGED;
            break;
        }
        struct sheet_reader rd = { b, s, &shared, 0 };
        read_sheet(&rd, busy);
        *why = rd.why;
    }
    if (!*why) {
        /* keep the file's answers, then see which formulas we agree to work out */
        for (int i = 0; i < b->nsheet && !*why; i++)
            for (int j = 0; j < b->sheet[i].nrow && !*why; j++)
                for (int k = 0; k < b->sheet[i].row[j].n; k++) {
                    struct xl_cell *c = b->sheet[i].row[j].cell[k];
                    if (c->now.formula && value_copy(&c->filed, &c->now.value))
                        *why = NO_MEMORY;
                }
        opening = 1;
        if (!*why && work_out(b, busy))
            *why = NO_MEMORY;
        opening = 0;
    }
    if (b->active < 0 || b->active >= b->nsheet || b->sheet[b->active].hidden)
        for (b->active = 0; b->active < b->nsheet - 1 && b->sheet[b->active].hidden;)
            b->active++;
out:
    for (int i = 0; i < shared.n; i++)
        free(shared.v[i]);
    free(shared.v);
    free(rel);
    free(book);
    if (*why) {
        xl_close(b);
        return 0;
    }
    return b;
}

struct xl_step {
    int sheet, row, col;
    struct xl_content before, after;
};

struct xl_undo {
    struct xl_step step;
    long serial_before, serial_after;
};

static void undo_free(struct xl_undo *u)
{
    content_free(&u->step.before);
    content_free(&u->step.after);
}

void xl_close(struct xl_book *b)
{
    if (!b)
        return;
    for (int i = 0; i < b->nsheet; i++) {
        struct xl_sheet *s = &b->sheet[i];
        for (int j = 0; j < s->nrow; j++) {
            for (int k = 0; k < s->row[j].n; k++) {
                struct xl_cell *c = s->row[j].cell[k];
                content_free(&c->now);
                if (c->was)
                    content_free(c->was);
                free(c->was);
                value_free(&c->filed);
                value_free(&c->first);
                free(c);
            }
            free(s->row[j].cell);
        }
        free(s->row);
        free(s->cols);
        free(s->merge);
        free(s->lock);
        free(s->master);
        free(s->xml);
    }
    free(b->sheet);
    for (int i = 0; i < b->nstyle; i++)
        free(b->style[i].added);
    free(b->style);
    free(b->numfmt);
    free(b->styles_xml);
    for (int i = 0; i < b->nundo + b->nredo; i++)
        undo_free(&b->undo[i]);
    free(b->undo);
    free(b->file);
    free(b);
}

/* --- showing -------------------------------------------------------------------------- */

void xl_shown(const struct xl_book *b, const struct xl_cell *c, char *out, int room)
{
    out[0] = 0;
    if (!c)
        return;
    const struct xl_value *v = &c->now.value;
    switch (v->type) {
    case XL_NUMBER:
        xlfmt_number(format_code(b, c->now.style), v->num, b->date1904, out, room);
        break;
    case XL_BOOL:
        snprintf(out, (size_t)room, "%s", v->num ? "TRUE" : "FALSE");
        break;
    case XL_STRING:
    case XL_ERROR: {
        size_t n = v->str ? strlen(v->str) : 0;
        if (n >= (size_t)room) {
            n = (size_t)room - 1;
            while (n && (v->str[n] & 0xc0) == 0x80)
                n--;
        }
        memcpy(out, v->str ? v->str : "", n);
        out[n] = 0;
        break;
    }
    default:
        break;
    }
}

/* --- typing --------------------------------------------------------------------------- */

/* A number as it's typed: 1200, 1,200.50, -3, 2e5, 15%. */
static int typed_number(const char *s, double *out, int *percent, int *decimals)
{
    char clean[64];
    int n = 0, digits = 0, since_comma = -1, groups = 0, first_group = 0, point = 0;
    *percent = *decimals = 0;
    if (*s == '-' || *s == '+')
        clean[n++] = *s++;
    for (; *s && n < 60; s++) {
        if (*s >= '0' && *s <= '9') {
            clean[n++] = *s;
            digits++;
            if (point)
                (*decimals)++;
            else if (since_comma >= 0)
                since_comma++;
            else
                first_group++;
        } else if (*s == ',' && !point && digits) {
            if (since_comma >= 0 && since_comma != 3)
                return 0;
            since_comma = 0;
            groups++;
        } else if (*s == '.' && !point) {
            point = 1;
            clean[n++] = '.';
        } else {
            break;
        }
    }
    if (!digits || (groups && (since_comma != 3 || first_group > 3)))
        return 0;
    if ((*s == 'e' || *s == 'E') && n < 50) {
        const char *q = s + 1;
        int sign = *q == '+' || *q == '-';
        if (q[sign] >= '0' && q[sign] <= '9') {
            clean[n++] = 'e';
            if (sign)
                clean[n++] = *q++;
            while (*q >= '0' && *q <= '9' && n < 60)
                clean[n++] = *q++;
            s = q;
        }
    }
    if (*s == '%') {
        *percent = 1;
        s++;
    }
    if (*s)
        return 0;
    clean[n] = 0;
    double d = strtod(clean, 0);
    if (!isfinite(d))
        return 0;
    *out = *percent ? d / 100 : d;
    return 1;
}

static int a_number(const char **s, int max, int *v)
{
    int n = 0;
    *v = 0;
    while (**s >= '0' && **s <= '9' && n < max)
        *v = *v * 10 + *(*s)++ - '0', n++;
    return n;
}

/* 27/11/2026 (the day first, as here and in France). */
static int typed_date(const struct xl_book *b, const char *s, double *out)
{
    int d, m, y;
    if (!a_number(&s, 2, &d) || *s++ != '/' || !a_number(&s, 2, &m) || *s++ != '/')
        return 0;
    int n = a_number(&s, 4, &y);
    if (*s || (n != 2 && n != 4))
        return 0;
    if (n == 2)
        y += y < 30 ? 2000 : 1900;
    *out = xlfmt_date(y, m, d, b->date1904);
    return *out >= 0;
}

static int typed_time(const char *s, double *out)
{
    int h, m, sec = 0;
    if (!a_number(&s, 2, &h) || *s++ != ':' || a_number(&s, 2, &m) != 2)
        return 0;
    if (*s == ':') {
        s++;
        if (a_number(&s, 2, &sec) != 2)
            return 0;
    }
    if (*s || h > 23 || m > 59 || sec > 59)
        return 0;
    *out = (h * 3600 + m * 60 + sec) / 86400.0;
    return 1;
}

/* Capitals for cells and functions; text and sheets' names stay. Brackets left
 * open are closed. */
static char *tidy_formula(const char *s)
{
    struct str out = { 0 };
    int open = 0;
    while (*s == ' ')
        s++;
    while (*s) {
        if (*s == '"' || *s == '\'') {
            char q = *s;
            add_n(&out, s++, 1);
            while (*s && *s != q)
                add_n(&out, s++, 1);
            if (*s)
                add_n(&out, s++, 1);
            continue;
        }
        const char *w = s;
        while ((*w | 32) >= 'a' && (*w | 32) <= 'z')
            w++;
        while ((*w >= '0' && *w <= '9') || (*w | 32) == '_' || ((*w | 32) >= 'a' && (*w | 32) <= 'z') || *w == '.')
            w++;
        if (w > s) {
            for (; s < w; s++) {
                char c = *s;
                if (*w != '!' && c >= 'a' && c <= 'z')
                    c = (char)(c - 32);
                add_n(&out, &c, 1);
            }
            continue;
        }
        open += *s == '(';
        open -= *s == ')';
        add_n(&out, s++, 1);
    }
    while (out.n && out.v[out.n - 1] == ' ')
        out.v[--out.n] = 0;
    while (open-- > 0)
        add(&out, ")");
    return done_str(&out);
}

static enum xlfmt_kind style_kind(const struct xl_book *b, int style)
{
    return xlfmt_kind(format_code(b, style));
}

/* An attribute set in a start tag (written XML); NULL without memory. */
static char *with_attr(const char *xml, const char *name, long value)
{
    struct str out = { 0 };
    struct xml x;
    xml_init(&x, xml, strlen(xml));
    if (xml_next(&x) != XML_START)
        return 0;
    char text[32];
    snprintf(text, sizeof(text), "%ld", value);
    for (int i = 0; i < x.nattr; i++) {
        if ((int)strlen(name) == x.attr[i].n && !memcmp(name, x.attr[i].p, (size_t)x.attr[i].n)) {
            add_n(&out, xml, (size_t)(x.value[i].p - xml));
            add(&out, text);
            add(&out, x.value[i].p + x.value[i].n);
            return done_str(&out);
        }
    }
    size_t at = (size_t)(x.name.p + x.name.n - xml);
    add_n(&out, xml, at);
    add(&out, " ");
    add(&out, name);
    add(&out, "=\"");
    add(&out, text);
    add(&out, "\"");
    add(&out, xml + at);
    return done_str(&out);
}

/* The XML of cell format `which` in the file's styles, or NULL. */
static char *style_xml(const struct xl_book *b, int which)
{
    if (which >= b->file_styles)
        return b->style[which].added ? strdup(b->style[which].added) : 0;
    struct xml x;
    if (!b->styles_xml || root(&x, b->styles_xml, b->styles_len, "styleSheet"))
        return 0;
    int top = x.depth;
    while (xml_child(&x, top)) {
        if (!is(&x, "cellXfs"))
            continue;
        int part = x.depth, i = 0;
        while (xml_child(&x, part)) {
            if (!is(&x, "xf"))
                continue;
            uint32_t from = start_of(&x, b->styles_xml);
            skip(&x);
            if (i++ == which) {
                struct str s = { 0 };
                add_n(&s, b->styles_xml + from, (size_t)(x.p - b->styles_xml) - from);
                return done_str(&s);
            }
        }
    }
    return 0;
}

/* A cell format like `base` but with number format `numfmt` (one of Excel's
 * own). base itself if it can't be had. */
static int style_with(struct xl_book *b, int base, int numfmt)
{
    char *from = style_xml(b, base);
    char *a = from ? with_attr(from, "numFmtId", numfmt) : 0;
    char *made = a ? with_attr(a, "applyNumberFormat", 1) : 0;
    free(from);
    free(a);
    if (!made)
        return base;
    for (int i = b->file_styles; i < b->nstyle; i++)
        if (b->style[i].added && !strcmp(b->style[i].added, made)) {
            free(made);
            return i;
        }
    struct xl_style *s = b->nstyle < STYLE_LIMIT ? realloc(b->style, (size_t)(b->nstyle + 1) * sizeof(*s)) : 0;
    if (!s) {
        free(made);
        return base;
    }
    b->style = s;
    s[b->nstyle] = s[base];
    s[b->nstyle].numfmt = numfmt;
    s[b->nstyle].added = made;
    return b->nstyle++;
}

/* What was typed, as a cell's content in a cell whose format is `style`. 0, or
 * one of the XL_ errors. */
static int parse(struct xl_book *b, const char *typed, int style, struct xl_content *out)
{
    *out = (struct xl_content){ .style = (uint16_t)style };
    size_t len = strlen(typed);
    if (len > XL_TEXT_MAX)
        return XL_TOO_MUCH;
    if (typed[0] == '=' && typed[1]) {
        if (len > 8192)
            return XL_TOO_MUCH;
        char *f = tidy_formula(typed + 1);
        if (!f)
            return XL_NOMEM;
        enum fm_check c = fm_check(b, f);
        if (c != FM_OK) {
            free(f);
            return c == FM_UNKNOWN ? XL_UNKNOWN : XL_BAD_FORMULA;
        }
        out->formula = f;
        return 0;
    }
    size_t from = 0, to = len;
    while (from < to && typed[from] == ' ')
        from++;
    while (to > from && typed[to - 1] == ' ')
        to--;
    char word[64] = "";
    if (to - from < sizeof(word))
        snprintf(word, sizeof(word), "%.*s", (int)(to - from), typed + from);
    double d;
    int percent, decimals;
    enum xlfmt_kind now = style_kind(b, style);
    if (!len)
        return 0;
    if (word[0] && typed_number(word, &d, &percent, &decimals)) {
        if (percent && now != XLFMT_PERCENT)
            out->style = (uint16_t)style_with(b, style, decimals ? 10 : 9);
        else if (!percent && now == XLFMT_PERCENT)
            d /= 100;                   /* "50" in a percentage cell is 50% */
        out->value = (struct xl_value){ XL_NUMBER, d, 0 };
        return 0;
    }
    if (word[0] && typed_date(b, word, &d)) {
        if (now != XLFMT_DATE)
            out->style = (uint16_t)style_with(b, style, 14);
        out->value = (struct xl_value){ XL_NUMBER, d, 0 };
        return 0;
    }
    if (word[0] && typed_time(word, &d)) {
        if (now != XLFMT_TIME)
            out->style = (uint16_t)style_with(b, style, 20);
        out->value = (struct xl_value){ XL_NUMBER, d, 0 };
        return 0;
    }
    static const char *const truth[2] = { "FALSE", "TRUE" };
    for (int t = 0; t < 2; t++) {
        const char *w = truth[t], *p = word;
        while (*w && (*p == *w || *p == *w + 32))
            p++, w++;
        if (!*w && !*p) {
            out->value = (struct xl_value){ XL_BOOL, t, 0 };
            return 0;
        }
    }
    out->value.type = XL_STRING;
    out->value.str = strdup(typed[0] == '\'' ? typed + 1 : typed);
    return out->value.str ? 0 : XL_NOMEM;
}

void xl_entry(const struct xl_book *b, const struct xl_cell *c, char *out, int room)
{
    out[0] = 0;
    if (!c)
        return;
    if (c->now.formula) {
        snprintf(out, (size_t)room, "=%s", c->now.formula);
        return;
    }
    const struct xl_value *v = &c->now.value;
    if (v->type == XL_NUMBER) {
        enum xlfmt_kind k = style_kind(b, c->now.style);
        char n[48];
        double whole = floor(v->num);
        if (k == XLFMT_DATE && v->num >= 1 && v->num < 2958466 && v->num == whole) {
            xlfmt_number("d/m/yyyy", v->num, b->date1904, out, room);
        } else if (k == XLFMT_TIME && v->num >= 0 && v->num < 1) {
            xlfmt_number("h:mm:ss", v->num, b->date1904, out, room);
        } else if (k == XLFMT_PERCENT) {
            xlfmt_plain(v->num * 100, 15, n, sizeof(n));
            snprintf(out, (size_t)room, "%s%%", n);
        } else {
            xlfmt_plain(v->num, 15, out, room);
        }
        return;
    }
    xl_shown(b, c, out, room);
    if (v->type == XL_STRING && *out) {
        /* words that would be read as something else keep their ' */
        double d;
        int p, q;
        char first = out[0];
        const char *s = out;
        int looks = first == '\'' || first == '=' || typed_number(s, &d, &p, &q) || typed_date(b, s, &d) ||
                    typed_time(s, &d);
        const char *w = (first | 32) == 't' ? "true" : "false";
        while (*w && (*s | 32) == *w)
            s++, w++;
        looks |= !*w && !*s;
        size_t n = strlen(out);
        if (looks && n + 1 < (size_t)room) {
            memmove(out + 1, out, n + 1);
            out[0] = '\'';
        }
    }
}

/* --- changing ------------------------------------------------------------------------- */

/* Makes a cell hold `what` (copied). 0 or -1. */
static int apply(struct xl_cell *c, const struct xl_content *what)
{
    struct xl_content next;
    if (content_copy(&next, what))
        return -1;
    if (!c->was) {
        struct xl_content *was = calloc(1, sizeof(*was));
        struct xl_content original = c->now;
        if (c->now.formula)
            original.value = c->filed;          /* as the file has it */
        if (!was || content_copy(was, &original)) {
            free(was);
            content_free(&next);
            return -1;
        }
        c->was = was;
    }
    content_free(&c->now);
    c->now = next;
    if (content_same(&c->now, c->was)) {        /* back as the file had it */
        content_free(&c->now);
        c->now = *c->was;
        free(c->was);
        c->was = 0;
        c->flags &= (uint8_t)~XL_MOVED;
    }
    return 0;
}

static void note_changes(struct xl_book *b)
{
    for (int i = 0; i < b->nsheet; i++) {
        struct xl_sheet *s = &b->sheet[i];
        s->changed = 0;
        for (int j = 0; j < s->nrow && !s->changed; j++)
            for (int k = 0; k < s->row[j].n; k++)
                if (s->row[j].cell[k]->was || (s->row[j].cell[k]->flags & XL_MOVED))
                    s->changed = 1;
    }
}

int xl_set(struct xl_book *b, int sheet, int row, int col, const char *typed)
{
    if (sheet < 0 || sheet >= b->nsheet || row < 0 || row >= XL_MAX_ROWS || col < 0 || col >= XL_MAX_COLS)
        return XL_CANT_CHANGE;
    struct xl_sheet *s = &b->sheet[sheet];
    int r = row, k = col;
    xl_anchor(s, &r, &k, 0);
    if (r != row || k != col)
        return XL_CANT_CHANGE;
    for (int i = 0; i < s->nlock; i++)
        if (in_range(&s->lock[i], row, col))
            return XL_CANT_CHANGE;
    struct xl_cell *c = xl_get(s, row, col);
    if (c && (c->flags & XL_LOCKED))
        return XL_CANT_CHANGE;
    /* typed back what it already says (a long number, a formula we didn't write) */
    char said[1024];
    if (c) {
        xl_entry(b, c, said, sizeof(said));
        if (!strcmp(said, typed))
            return 0;
    } else if (!*typed) {
        return 0;
    }
    struct xl_content next;
    int err = parse(b, typed, c ? c->now.style : 0, &next);
    if (err)
        return err;
    if (c && content_same(&next, &c->now)) {
        content_free(&next);
        return 0;
    }
    if (!c) {
        if (b->cells >= CELL_LIMIT || (s->nrow >= ROW_LIMIT)) {
            content_free(&next);
            return XL_TOO_MUCH;
        }
        if (!(c = make_cell(b, s, row, col))) {
            content_free(&next);
            return XL_NOMEM;
        }
    }
    if (b->nundo + b->nredo + 1 > b->cap_undo) {
        int cap = b->cap_undo * 2 + 32;
        struct xl_undo *u = realloc(b->undo, (size_t)cap * sizeof(*u));
        if (!u) {
            content_free(&next);
            return XL_NOMEM;
        }
        b->undo = u;
        b->cap_undo = cap;
    }
    struct xl_undo u = { .step = { sheet, row, col, { 0 }, { 0 } } };
    if (content_copy(&u.step.before, &c->now) || apply(c, &next)) {
        undo_free(&u);
        content_free(&next);
        return XL_NOMEM;
    }
    u.step.after = next;
    int rings = b->rings;
    if (work_out(b, 0)) {
        apply(c, &u.step.before);
        undo_free(&u);
        return XL_NOMEM;
    }
    if (b->rings > rings && u.step.after.formula) {
        apply(c, &u.step.before);
        undo_free(&u);
        work_out(b, 0);
        note_changes(b);
        return XL_CIRCULAR;
    }
    /* what was undone can't be done again now */
    for (int i = b->nundo; i < b->nundo + b->nredo; i++)
        undo_free(&b->undo[i]);
    b->nredo = 0;
    if (b->nundo == UNDO_LIMIT) {
        undo_free(&b->undo[0]);
        memmove(b->undo, b->undo + 1, (size_t)(--b->nundo) * sizeof(*b->undo));
    }
    u.serial_before = b->serial;
    u.serial_after = b->serial = ++b->next_serial;
    b->undo[b->nundo++] = u;
    note_changes(b);
    return 1;
}

static int step(struct xl_book *b, int redo, int *sheet, int *row, int *col)
{
    if (redo ? !b->nredo : !b->nundo)
        return 0;
    struct xl_undo *u = &b->undo[redo ? b->nundo : b->nundo - 1];
    struct xl_cell *c = xl_get(&b->sheet[u->step.sheet], u->step.row, u->step.col);
    if (!c || apply(c, redo ? &u->step.after : &u->step.before) || work_out(b, 0))
        return 0;
    b->serial = redo ? u->serial_after : u->serial_before;
    b->nundo += redo ? 1 : -1;
    b->nredo += redo ? -1 : 1;
    *sheet = u->step.sheet;
    *row = u->step.row;
    *col = u->step.col;
    note_changes(b);
    return 1;
}

int xl_undo(struct xl_book *b, int *sheet, int *row, int *col) { return step(b, 0, sheet, row, col); }
int xl_redo(struct xl_book *b, int *sheet, int *row, int *col) { return step(b, 1, sheet, row, col); }
int xl_can_undo(const struct xl_book *b) { return b->nundo > 0; }
int xl_can_redo(const struct xl_book *b) { return b->nredo > 0; }
int xl_dirty(const struct xl_book *b) { return b->serial != b->saved_serial; }
void xl_saved(struct xl_book *b) { b->saved_serial = b->serial; }

/* --- writing -------------------------------------------------------------------------- */

/* Must this cell be written anew? */
static int rewritten(const struct xl_sheet *s, const struct xl_cell *c)
{
    if (c->was || (c->flags & XL_MOVED))
        return 1;
    if (c->shared >= 0 && !(c->flags & XL_MASTER) && c->shared < s->nmaster && s->master[c->shared] &&
        s->master[c->shared]->was)
        return 1;                       /* the formula it borrows is going */
    return 0;
}

/* Does the file's <f> still say this cell's formula? */
static int keeps_f(const struct xl_sheet *s, const struct xl_cell *c)
{
    if (c->was || !c->f_to)
        return 0;
    if (c->shared >= 0 && !(c->flags & XL_MASTER))
        return c->shared < s->nmaster && s->master[c->shared] && !s->master[c->shared]->was;
    return 1;
}

static int is_nothing(const struct xl_content *c)
{
    return !c->formula && c->value.type == XL_EMPTY && !c->style;
}

static void tag(struct str *o, const char *prefix, const char *name, const char *before)
{
    add(o, before);                     /* "<" or "</" */
    add(o, prefix);
    add(o, name);
}

static void emit_cell(struct str *o, const struct xl_sheet *s, const char *px, int row, const struct xl_cell *c)
{
    const struct xl_content *now = &c->now;
    if (is_nothing(now))
        return;
    char name[8];
    xl_column_name(c->col, name);
    tag(o, px, "c", "<");
    add(o, " r=\"");
    add(o, name);
    add_long(o, row + 1);
    add(o, "\"");
    if (now->style) {
        add(o, " s=\"");
        add_long(o, now->style);
        add(o, "\"");
    }
    const struct xl_value *v = &now->value;
    if (!now->formula && v->type == XL_EMPTY) {
        add(o, "/>");
        return;
    }
    if (v->type == XL_STRING)
        add(o, now->formula ? " t=\"str\"" : " t=\"inlineStr\"");
    else if (v->type == XL_BOOL)
        add(o, " t=\"b\"");
    else if (v->type == XL_ERROR)
        add(o, " t=\"e\"");
    add(o, ">");
    if (now->formula) {
        if (keeps_f(s, c)) {
            add_n(o, s->xml + c->f_from, c->f_to - c->f_from);
        } else {
            tag(o, px, "f", "<");
            add(o, ">");
            add_xml(o, now->formula);
            tag(o, px, "f", "</");
            add(o, ">");
        }
    }
    if (v->type == XL_STRING && !now->formula) {
        tag(o, px, "is", "<");
        add(o, ">");
        tag(o, px, "t", "<");
        add(o, " xml:space=\"preserve\">");
        add_xml(o, v->str);
        tag(o, px, "t", "</");
        add(o, ">");
        tag(o, px, "is", "</");
        add(o, ">");
    } else if (v->type != XL_EMPTY) {
        tag(o, px, "v", "<");
        add(o, ">");
        if (v->type == XL_STRING || v->type == XL_ERROR) {
            add_xml(o, v->str ? v->str : "");
        } else {
            char t[40];
            snprintf(t, sizeof(t), "%.17g", v->num);
            add(o, t);
        }
        tag(o, px, "v", "</");
        add(o, ">");
    }
    tag(o, px, "c", "</");
    add(o, ">");
}

/* The start tag at [from, ...) written with r="ref" and without spans, and
 * closed with `end` (">" or "/>"). */
static void start_tag(struct str *o, const char *from, size_t len, const char *ref, const char *end)
{
    struct xml x;
    xml_init(&x, from, len);
    if (xml_next(&x) != XML_START) {
        o->failed = 1;
        return;
    }
    add(o, "<");
    add_n(o, x.name.p, (size_t)x.name.n);
    add(o, " r=\"");
    add(o, ref);
    add(o, "\"");
    for (int i = 0; i < x.nattr; i++) {
        if ((x.attr[i].n == 1 && x.attr[i].p[0] == 'r') || (x.attr[i].n == 5 && !memcmp(x.attr[i].p, "spans", 5)))
            continue;
        add(o, " ");
        add_n(o, x.attr[i].p, (size_t)x.attr[i].n);
        add(o, "=\"");
        for (int k = 0; k < x.value[i].n; k++)
            if (x.value[i].p[k] == '"')
                add(o, "&quot;");
            else
                add_n(o, x.value[i].p + k, 1);
        add(o, "\"");
    }
    add(o, end);
}

/* A cell's own bytes, with where it is added in (for a sheet that didn't say). */
static void copy_cell(struct str *o, const struct xl_sheet *s, int row, const struct xl_cell *c)
{
    if (!s->implicit) {
        add_n(o, s->xml + c->from, c->to - c->from);
        return;
    }
    struct xml x;
    xml_init(&x, s->xml + c->from, c->to - c->from);
    if (xml_next(&x) != XML_START) {
        o->failed = 1;
        return;
    }
    const char *p = x.p;                /* after the start tag */
    int closed = p > s->xml + c->from + 1 && p[-2] == '/';
    char ref[24], name[8];
    xl_column_name(c->col, name);
    snprintf(ref, sizeof(ref), "%s%d", name, row + 1);
    start_tag(o, s->xml + c->from, c->to - c->from, ref, closed ? "/>" : ">");
    add_n(o, p, (size_t)(s->xml + c->to - p));
}

static void emit_row(struct str *o, const struct xl_sheet *s, const char *px, const struct xl_row *r)
{
    char ref[16];
    snprintf(ref, sizeof(ref), "%d", r->row + 1);
    if (r->to) {
        start_tag(o, s->xml + r->from, r->to - r->from, ref, ">");
    } else {
        tag(o, px, "row", "<");
        add(o, " r=\"");
        add(o, ref);
        add(o, "\">");
    }
    for (int k = 0; k < r->n; k++) {
        const struct xl_cell *c = r->cell[k];
        if (c->to && !rewritten(s, c))
            copy_cell(o, s, r->row, c);
        else
            emit_cell(o, s, px, r->row, c);
    }
    tag(o, px, "row", "</");
    add(o, ">");
}

/* The sheet's XML as it now is: the file's, with the rows that changed written
 * again. */
static char *sheet_xml(const struct xl_sheet *s, void (*busy)(void))
{
    struct xml x;
    if (root(&x, s->xml, s->len, "worksheet"))
        return 0;
    char px[24];
    const char *colon = memchr(x.name.p, ':', (size_t)x.name.n);
    snprintf(px, sizeof(px), "%.*s", colon ? (int)(colon - x.name.p) + 1 : 0, x.name.p);
    int top = x.depth;
    size_t data_from = 0, open_end = 0, data_to = 0, dim_from = 0, dim_to = 0;
    int empty = 0;
    while (xml_child(&x, top)) {
        if (is(&x, "dimension")) {
            dim_from = start_of(&x, s->xml);
            skip(&x);
            dim_to = (size_t)(x.p - s->xml);
        } else if (is(&x, "sheetData")) {
            data_from = start_of(&x, s->xml);
            open_end = (size_t)(x.p - s->xml);
            empty = x.closing;
            skip(&x);
            data_to = (size_t)(x.p - s->xml);
            break;
        }
    }
    if (!data_to)
        return 0;
    struct str o = { 0 };
    size_t pos = 0;
    if (dim_to) {                       /* how far the cells go */
        add_n(&o, s->xml, dim_from);
        tag(&o, px, "dimension", "<");
        char name[8];
        xl_column_name(s->columns ? s->columns - 1 : 0, name);
        add(&o, " ref=\"A1:");
        add(&o, name);
        add_long(&o, s->rows ? s->rows : 1);
        add(&o, "\"/>");
        pos = dim_to;
    }
    add_n(&o, s->xml + pos, data_from - pos);
    /* where the last </sheetData> starts */
    size_t close = data_to;
    if (!empty) {
        while (close > open_end && !(s->xml[close - 1] == '<'))
            close--;
        close--;
    }
    if (empty) {
        tag(&o, px, "sheetData", "<");
        add(&o, ">");
    } else {
        add_n(&o, s->xml + data_from, open_end - data_from);
    }
    pos = open_end;
    for (int i = 0; i < s->nrow; i++) {
        const struct xl_row *r = &s->row[i];
        if (busy && !(i & 511))
            busy();
        int anew = s->implicit, anything = 0;
        for (int k = 0; k < r->n; k++) {
            anew |= rewritten(s, r->cell[k]);
            anything |= !is_nothing(&r->cell[k]->now);
        }
        if (r->to) {
            if (r->from < pos || r->to > close) {
                free(o.v);
                return 0;
            }
            add_n(&o, s->xml + pos, r->from - pos);
            if (anew)
                emit_row(&o, s, px, r);
            else
                add_n(&o, s->xml + r->from, r->to - r->from);
            pos = r->to;
        } else if (anything) {
            emit_row(&o, s, px, r);
        }
    }
    if (!empty) {
        add_n(&o, s->xml + pos, close - pos);
        add_n(&o, s->xml + close, data_to - close);
    } else {
        tag(&o, px, "sheetData", "</");
        add(&o, ">");
    }
    add_n(&o, s->xml + data_to, s->len - data_to);
    return done_str(&o);
}

/* styles.xml with the formats LiteSuite added, or NULL. */
static char *styles_with_new(const struct xl_book *b)
{
    struct xml x;
    if (!b->styles_xml || root(&x, b->styles_xml, b->styles_len, "styleSheet"))
        return 0;
    int top = x.depth;
    while (xml_child(&x, top)) {
        if (!is(&x, "cellXfs"))
            continue;
        size_t from = start_of(&x, b->styles_xml), open_end = (size_t)(x.p - b->styles_xml);
        if (x.closing)
            return 0;
        skip(&x);
        size_t close = (size_t)(x.p - b->styles_xml);
        while (close > open_end && b->styles_xml[close - 1] != '<')
            close--;
        close--;
        struct str o = { 0 }, start = { 0 };
        add_n(&start, b->styles_xml + from, open_end - from);
        char *s = done_str(&start);
        char *counted = s ? with_attr(s, "count", b->nstyle) : 0;
        free(s);
        if (!counted)
            return 0;
        add_n(&o, b->styles_xml, from);
        add(&o, counted);
        free(counted);
        add_n(&o, b->styles_xml + open_end, close - open_end);
        for (int i = b->file_styles; i < b->nstyle; i++)
            add(&o, b->style[i].added ? b->style[i].added : "");
        add(&o, b->styles_xml + close);
        return done_str(&o);
    }
    return 0;
}

/* workbook.xml asking Excel to work every formula out again when it opens it:
 * we can't know the answers of the ones we left alone. */
static char *ask_to_recalculate(const char *book, size_t len)
{
    struct xml x;
    if (root(&x, book, len, "workbook"))
        return 0;
    char px[24];
    const char *colon = memchr(x.name.p, ':', (size_t)x.name.n);
    snprintf(px, sizeof(px), "%.*s", colon ? (int)(colon - x.name.p) + 1 : 0, x.name.p);
    int top = x.depth;
    size_t after = 0;
    struct str o = { 0 };
    while (xml_child(&x, top)) {
        if (is(&x, "calcPr")) {
            size_t from = start_of(&x, book), open_end = (size_t)(x.p - book);
            struct str start = { 0 };
            add_n(&start, book + from, open_end - from);
            char *s = done_str(&start);
            char *set = s ? with_attr(s, "fullCalcOnLoad", 1) : 0;
            free(s);
            if (!set)
                return 0;
            add_n(&o, book, from);
            add(&o, set);
            free(set);
            add(&o, book + open_end);
            return done_str(&o);
        }
        int comes_before = is(&x, "sheets") || is(&x, "functionGroups") || is(&x, "externalReferences") ||
                           is(&x, "definedNames");
        skip(&x);
        if (comes_before)
            after = (size_t)(x.p - book);
    }
    if (!after)
        return 0;
    add_n(&o, book, after);
    tag(&o, px, "calcPr", "<");
    add(&o, " fullCalcOnLoad=\"1\"/>");
    add(&o, book + after);
    return done_str(&o);
}

/* A part without the elements `name` whose attribute `attr` ends with `ends`. */
static char *without(const char *text, size_t len, const char *top_name, const char *name, const char *attr,
                     const char *ends)
{
    struct xml x;
    if (root(&x, text, len, top_name))
        return 0;
    int top = x.depth;
    while (xml_child(&x, top)) {
        char v[200];
        if (!is(&x, name) || !xml_attr(&x, attr, v, sizeof(v)))
            continue;
        size_t n = strlen(v), m = strlen(ends);
        if (n < m || strcmp(v + n - m, ends))
            continue;
        size_t from = start_of(&x, text);
        skip(&x);
        struct str o = { 0 };
        add_n(&o, text, from);
        add(&o, x.p);
        return done_str(&o);
    }
    return 0;
}

/* The reopened file holds what we hold. */
static int same_book(const struct xl_book *a, const struct xl_book *b)
{
    if (a->nsheet != b->nsheet)
        return 0;
    for (int i = 0; i < a->nsheet; i++) {
        const struct xl_sheet *s = &a->sheet[i], *t = &b->sheet[i];
        long here = 0, there = 0;
        for (int j = 0; j < s->nrow; j++)
            for (int k = 0; k < s->row[j].n; k++) {
                const struct xl_content *c = &s->row[j].cell[k]->now;
                if (!c->formula && c->value.type == XL_EMPTY)
                    continue;
                here++;
                const struct xl_cell *o = xl_get(t, s->row[j].row, s->row[j].cell[k]->col);
                if (!o || o->now.style != c->style || !o->now.formula != !c->formula)
                    return 0;
                if (c->formula ? strcmp(c->formula, o->now.formula) != 0
                               : o->now.value.type != c->value.type || !value_same(&o->now.value, &c->value))
                    return 0;
                /* an answer we wrote must read back */
                if (c->formula && c->value.type != XL_EMPTY && !value_same(&o->now.value, &c->value))
                    return 0;
            }
        for (int j = 0; j < t->nrow; j++)
            for (int k = 0; k < t->row[j].n; k++) {
                const struct xl_content *c = &t->row[j].cell[k]->now;
                there += c->formula || c->value.type != XL_EMPTY;
            }
        if (here != there)
            return 0;
    }
    return 1;
}

uint8_t *xl_save(struct xl_book *b, size_t *len, void (*busy)(void))
{
    struct zip_change change[SHEET_LIMIT + 8];
    char *made[SHEET_LIMIT + 8];
    int n = 0, nmade = 0, failed = 0, any = 0, formulas = b->formulas_in_file > 0;
    uint8_t *out = 0;

    for (int i = 0; i < b->nsheet && !failed; i++) {
        struct xl_sheet *s = &b->sheet[i];
        if (!s->changed)
            continue;
        any = 1;
        char *text = sheet_xml(s, busy);
        if (!text) {
            failed = 1;
            break;
        }
        made[nmade++] = text;
        change[n++] = (struct zip_change){ s->part, (const uint8_t *)text, strlen(text) };
        for (int j = 0; j < s->nrow && !formulas; j++)
            for (int k = 0; k < s->row[j].n; k++)
                formulas |= s->row[j].cell[k]->now.formula != 0;
    }

    char part[200], dir[200], rels[240], styles[200] = "", chain[200] = "";
    workbook_part(&b->zip, part, sizeof(part));
    folder_of(part, dir, sizeof(dir));
    rels_of(part, rels, sizeof(rels));
    struct rel *rel = calloc(RELS, sizeof(*rel));
    int nrel = rel ? read_rels(&b->zip, rels, rel, RELS) : 0;
    for (int i = 0; i < nrel; i++) {
        if (!strcmp(rel[i].type, "styles") && !styles[0])
            target_name(dir, rel[i].target, styles, sizeof(styles));
        if (!strcmp(rel[i].type, "calcChain"))
            target_name(dir, rel[i].target, chain, sizeof(chain));
    }
    free(rel);
    failed |= !rel;

    if (!failed && any && b->nstyle > b->file_styles && styles[0]) {
        char *text = styles_with_new(b);
        if (!text) {
            failed = 1;
        } else {
            made[nmade++] = text;
            change[n++] = (struct zip_change){ styles, (const uint8_t *)text, strlen(text) };
        }
    }
    if (!failed && any && formulas) {
        size_t blen = 0;
        char *book = (char *)zip_read(&b->zip, part, PART_LIMIT, &blen);
        char *text = book ? ask_to_recalculate(book, blen) : 0;
        free(book);
        if (text) {
            made[nmade++] = text;
            change[n++] = (struct zip_change){ part, (const uint8_t *)text, strlen(text) };
        }
    }
    /* calcChain.xml lists the formulas' cells; Excel makes it again. One that
     * still listed a cell without one would count as damage. */
    if (!failed && any && chain[0]) {
        change[n++] = (struct zip_change){ chain, 0, 0 };
        static const char *const lists[2] = { 0, "[Content_Types].xml" };
        for (int i = 0; i < 2; i++) {
            const char *name = i ? lists[1] : rels;
            size_t tlen = 0;
            char *old = (char *)zip_read(&b->zip, name, PART_LIMIT, &tlen);
            char *text = !old ? 0 : i ? without(old, tlen, "Types", "Override", "PartName", "/calcChain.xml")
                                      : without(old, tlen, "Relationships", "Relationship", "Target", "calcChain.xml");
            free(old);
            if (text) {
                made[nmade++] = text;
                change[n++] = (struct zip_change){ i ? "[Content_Types].xml" : rels, (const uint8_t *)text,
                                                   strlen(text) };
            }
        }
    }

    if (!failed)
        out = zip_write(&b->zip, change, n, len);
    for (int i = 0; i < nmade; i++)
        free(made[i]);
    if (!out)
        return 0;

    /* read it back: nothing is written unless it says what we hold */
    uint8_t *copy = malloc(*len + 1);
    const char *why = 0;
    struct xl_book *again = 0;
    if (copy) {
        memcpy(copy, out, *len);
        again = xl_open(copy, *len, &why, busy);
    }
    int good = again && same_book(b, again);
    xl_close(again);
    if (!good) {
        free(out);
        return 0;
    }
    return out;
}

uint8_t *xl_blank(size_t *len)
{
    static const char types[] = HEAD
        "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
        "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
        "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
        "<Override PartName=\"/xl/workbook.xml\" ContentType=\"application/"
        "vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml\"/>"
        "<Override PartName=\"/xl/worksheets/sheet1.xml\" ContentType=\"application/"
        "vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>"
        "<Override PartName=\"/xl/styles.xml\" ContentType=\"application/"
        "vnd.openxmlformats-officedocument.spreadsheetml.styles+xml\"/></Types>";
    static const char rels[] = HEAD
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"" R_NS "/officeDocument\" Target=\"xl/workbook.xml\"/></Relationships>";
    static const char book[] = HEAD
        "<workbook xmlns=\"" MAIN_NS "\" xmlns:r=\"" R_NS "\"><sheets>"
        "<sheet name=\"Sheet1\" sheetId=\"1\" r:id=\"rId1\"/></sheets></workbook>";
    static const char book_rels[] = HEAD
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"" R_NS "/worksheet\" Target=\"worksheets/sheet1.xml\"/>"
        "<Relationship Id=\"rId2\" Type=\"" R_NS "/styles\" Target=\"styles.xml\"/></Relationships>";
    static const char sheet[] = HEAD
        "<worksheet xmlns=\"" MAIN_NS "\"><dimension ref=\"A1\"/><sheetData/></worksheet>";
    static const char styles[] = HEAD
        "<styleSheet xmlns=\"" MAIN_NS "\">"
        "<fonts count=\"1\"><font><sz val=\"11\"/><name val=\"Calibri\"/><family val=\"2\"/></font></fonts>"
        "<fills count=\"2\"><fill><patternFill patternType=\"none\"/></fill>"
        "<fill><patternFill patternType=\"gray125\"/></fill></fills>"
        "<borders count=\"1\"><border><left/><right/><top/><bottom/><diagonal/></border></borders>"
        "<cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/></cellStyleXfs>"
        "<cellXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\"/></cellXfs>"
        "<cellStyles count=\"1\"><cellStyle name=\"Normal\" xfId=\"0\" builtinId=\"0\"/></cellStyles></styleSheet>";
#define PART(name, text) { name, (const uint8_t *)text, sizeof(text) - 1 }
    const struct zip_change parts[] = {
        PART("[Content_Types].xml", types), PART("_rels/.rels", rels), PART("xl/workbook.xml", book),
        PART("xl/_rels/workbook.xml.rels", book_rels), PART("xl/worksheets/sheet1.xml", sheet),
        PART("xl/styles.xml", styles),
    };
#undef PART
    return zip_write(0, parts, (int)(sizeof(parts) / sizeof(parts[0])), len);
}

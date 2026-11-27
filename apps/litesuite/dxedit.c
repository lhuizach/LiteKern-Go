/* Changing a Word document (dxedit.h). No calls to the system here, so
 * tests/litesuite checks it on its own.
 *
 * To change a paragraph its XML is taken apart into a "model": the paragraph's
 * settings (<w:pPr>, kept as written), and its characters, each with its run's
 * settings (<w:rPr>, kept as written) and the link it's in. The model is
 * changed, written back as XML and read by docx.c again. Undo keeps the XML
 * from before and after. */
#include "dxedit.h"
#include "xml.h"
#include "kernel/text.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define UNDO_MAX 200
#define PARA_LIMIT 50000                /* characters in one paragraph being changed */
#define FMT_LIMIT 500

#define W_NS "http://schemas.openxmlformats.org/wordprocessingml/2006/main"
#define R_NS "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
#define HEAD "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
#define WORD_TYPE "application/vnd.openxmlformats-officedocument.wordprocessingml."
#define REL_TYPE "http://schemas.openxmlformats.org/officeDocument/2006/relationships/"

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
    if (n > SIZE_MAX / 4) {                 /* a length that went below nothing */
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

static void add(struct str *s, const char *p)
{
    add_n(s, p, strlen(p));
}

/* The string, or NULL if memory ran out. */
static char *done(struct str *s)
{
    add_n(s, "", 0);
    if (s->failed) {
        free(s->v);
        return 0;
    }
    return s->v;
}

static char *copy_n(const char *p, size_t n)
{
    struct str s = { 0 };
    add_n(&s, p, n);
    return done(&s);
}

static char *copy(const char *p)
{
    return copy_n(p, strlen(p));
}

/* --- pieces of XML -------------------------------------------------------------------- */

/* Past the rest of the element just started. */
static void skip_element(struct xml *x)
{
    int depth = x->depth;
    for (;;) {
        enum xml_kind k = xml_next(x);
        if ((k == XML_END && x->depth < depth) || k == XML_EOF || k == XML_ERROR)
            return;
    }
}

/* The whole of the element just started, as written. */
static struct xml_slice outer(struct xml *x)
{
    const char *from = x->name.p - 1;
    skip_element(x);
    return (struct xml_slice){ from, (int)(x->p - from) };
}

/* The order Word wants the settings in. */
static const char *const rpr_order[] = {
    "w:rStyle", "w:rFonts", "w:b", "w:bCs", "w:i", "w:iCs", "w:caps", "w:smallCaps", "w:strike", "w:dstrike",
    "w:outline", "w:shadow", "w:emboss", "w:imprint", "w:noProof", "w:snapToGrid", "w:vanish", "w:webHidden",
    "w:color", "w:spacing", "w:w", "w:kern", "w:position", "w:sz", "w:szCs", "w:highlight", "w:u", "w:effect",
    "w:bdr", "w:shd", "w:fitText", "w:vertAlign", "w:rtl", "w:cs", "w:em", "w:lang", "w:eastAsianLayout",
    "w:specVanish", "w:oMath", "w:rPrChange", 0,
};
static const char *const ppr_order[] = {
    "w:pStyle", "w:keepNext", "w:keepLines", "w:pageBreakBefore", "w:framePr", "w:widowControl", "w:numPr",
    "w:suppressLineNumbers", "w:pBdr", "w:shd", "w:tabs", "w:suppressAutoHyphens", "w:kinsoku", "w:wordWrap",
    "w:overflowPunct", "w:topLinePunct", "w:autoSpaceDE", "w:autoSpaceDN", "w:bidi", "w:adjustRightInd",
    "w:snapToGrid", "w:spacing", "w:ind", "w:contextualSpacing", "w:mirrorIndents", "w:suppressOverlap", "w:jc",
    "w:textDirection", "w:textAlignment", "w:textboxTightWrap", "w:outlineLvl", "w:divId", "w:cnfStyle", "w:rPr",
    "w:sectPr", "w:pPrChange", 0,
};

static int rank(const char *const *order, const char *name, int n)
{
    int i = 0;
    for (; order[i]; i++)
        if ((int)strlen(order[i]) == n && !memcmp(order[i], name, (size_t)n))
            return i;
    return i;
}

/* `whole` is "<tag>...</tag>", or "" for none. Its child `name` becomes `child`
 * (NULL: taken out), in its place in the order. The new whole ("" if empty). */
static char *set_child(const char *whole, const char *tag, const char *name, const char *child,
                       const char *const *order)
{
    struct str kids = { 0 };
    int mine = rank(order, name, (int)strlen(name)), put = !child;
    struct xml x;
    xml_init(&x, whole, strlen(whole));
    if (whole[0] && xml_child(&x, 0))
        while (xml_child(&x, 1)) {
            int same = xml_is(&x, name), r = rank(order, x.name.p, x.name.n);
            struct xml_slice s = outer(&x);
            if (same)
                continue;
            if (!put && r > mine) {
                add(&kids, child);
                put = 1;
            }
            add_n(&kids, s.p, (size_t)s.n);
        }
    if (!put)
        add(&kids, child);
    char *inside = done(&kids);
    if (!inside || !inside[0])
        return inside;
    struct str s = { 0 };
    add(&s, "<");
    add(&s, tag);
    add(&s, ">");
    add(&s, inside);
    add(&s, "</");
    add(&s, tag);
    add(&s, ">");
    free(inside);
    return done(&s);
}

/* The child `name` of `whole`, as written (malloc'd), or "" if it has none. */
static char *get_child(const char *whole, const char *name)
{
    struct xml x;
    xml_init(&x, whole, strlen(whole));
    if (whole[0] && xml_child(&x, 0))
        while (xml_child(&x, 1)) {
            if (!xml_is(&x, name))
                continue;
            struct xml_slice s = outer(&x);
            return copy_n(s.p, (size_t)s.n);
        }
    return copy("");
}

static int has_child(const char *whole, const char *name)
{
    char *c = get_child(whole, name);
    int has = c && c[0];
    free(c);
    return has;
}

/* *s through set_child. 0, or -1. */
static int change_child(char **s, const char *tag, const char *name, const char *child, const char *const *order)
{
    char *n = set_child(*s, tag, name, child, order);
    if (!n)
        return -1;
    free(*s);
    *s = n;
    return 0;
}

static int set_ppr(char **ppr, const char *name, const char *child)
{
    return change_child(ppr, "w:pPr", name, child, ppr_order);
}

static int set_rpr(char **rpr, const char *name, const char *child)
{
    return change_child(rpr, "w:rPr", name, child, rpr_order);
}

/* --- a paragraph taken apart ---------------------------------------------------------- */

struct fmt {
    char *rpr;                          /* "<w:rPr>...</w:rPr>", or "" */
    char *link;                         /* the <w:hyperlink ...> it's in, or "" */
};

struct model {
    char *open;                         /* "<w:p ...>" */
    char *ppr;                          /* "<w:pPr>...</w:pPr>", or "" */
    struct str before, after;           /* bookmarks: where they start, and end */
    uint32_t *ch;
    uint16_t *f;                        /* each character's fmt */
    int n, cap;
    struct fmt *fmt;
    int nfmt;
};

static void model_free(struct model *m)
{
    for (int i = 0; i < m->nfmt; i++) {
        free(m->fmt[i].rpr);
        free(m->fmt[i].link);
    }
    free(m->fmt);
    free(m->open);
    free(m->ppr);
    free(m->before.v);
    free(m->after.v);
    free(m->ch);
    free(m->f);
    memset(m, 0, sizeof(*m));
}

/* The index of that look, added if it's new; -1 if it can't be. */
static int fmt_id(struct model *m, const char *rpr, const char *link)
{
    for (int i = m->nfmt - 1; i >= 0; i--)
        if (!strcmp(m->fmt[i].rpr, rpr) && !strcmp(m->fmt[i].link, link))
            return i;
    if (m->nfmt >= FMT_LIMIT)
        return -1;
    struct fmt *v = realloc(m->fmt, (size_t)(m->nfmt + 1) * sizeof(*v));
    if (!v)
        return -1;
    m->fmt = v;
    char *a = copy(rpr), *b = copy(link);
    if (!a || !b) {
        free(a);
        free(b);
        return -1;
    }
    v[m->nfmt] = (struct fmt){ a, b };
    return m->nfmt++;
}

/* ndel characters at pos become the nins in ins, all with look f. */
static int model_splice(struct model *m, int pos, int ndel, const uint32_t *ins, int nins, int f)
{
    int n = m->n - ndel + nins;
    if (n > PARA_LIMIT)
        return -1;
    if (n > m->cap) {
        int cap = n + 64;
        uint32_t *ch = realloc(m->ch, (size_t)cap * sizeof(*ch));
        if (!ch)
            return -1;
        m->ch = ch;
        uint16_t *mf = realloc(m->f, (size_t)cap * sizeof(*mf));
        if (!mf)
            return -1;
        m->f = mf;
        m->cap = cap;
    }
    int tail = m->n - pos - ndel;
    if (tail > 0) {
        memmove(m->ch + pos + nins, m->ch + pos + ndel, (size_t)tail * sizeof(*m->ch));
        memmove(m->f + pos + nins, m->f + pos + ndel, (size_t)tail * sizeof(*m->f));
    }
    for (int i = 0; i < nins; i++) {
        m->ch[pos + i] = ins[i];
        m->f[pos + i] = (uint16_t)f;
    }
    m->n = n;
    return 0;
}

static int load_char(struct model *m, uint32_t c, int f)
{
    return model_splice(m, m->n, 0, &c, 1, f);
}

/* A <w:r>: its characters, just as docx.c counts them. -1 if it holds anything else. */
static int load_run(struct model *m, struct xml *x, const char *link)
{
    int depth = x->depth, f = -1;
    char *rpr = copy("");
    if (!rpr)
        return -1;
    while (xml_child(x, depth)) {
        if (xml_is(x, "w:rPr")) {
            struct xml_slice s = outer(x);
            free(rpr);
            rpr = copy_n(s.p, (size_t)s.n);
            if (!rpr || has_child(rpr, "w:vanish") || has_child(rpr, "w:specVanish"))
                goto fail;
            continue;
        }
        if (f < 0 && (f = fmt_id(m, rpr, link)) < 0)
            goto fail;
        if (xml_is(x, "w:t")) {
            int d = x->depth;
            for (;;) {
                enum xml_kind k = xml_next(x);
                if (k == XML_TEXT) {
                    int at = 0;
                    uint32_t cp;
                    while (xml_char(x->text, &at, x->cdata, &cp))
                        if (load_char(m, cp == '\n' || cp == '\r' || cp == '\t' ? ' ' : cp, f))
                            goto fail;
                } else if (k == XML_END && x->depth < d) {
                    break;
                } else {
                    goto fail;
                }
            }
            continue;
        }
        uint32_t c = 0;
        if (xml_is(x, "w:tab")) {
            c = '\t';
        } else if (xml_is(x, "w:cr")) {
            c = '\n';
        } else if (xml_is(x, "w:br")) {
            char type[24];
            xml_attr(x, "w:type", type, sizeof(type));
            if (type[0] && strcmp(type, "textWrapping"))
                goto fail;                      /* a page or column break */
            c = '\n';
        } else if (xml_is(x, "w:noBreakHyphen")) {
            c = 0x2011;
        } else if (xml_is(x, "w:softHyphen")) {
            c = 0xad;
        } else if (!xml_is(x, "w:lastRenderedPageBreak")) {
            goto fail;
        }
        if (c && load_char(m, c, f))
            goto fail;
        skip_element(x);
    }
    free(rpr);
    return 0;
fail:
    free(rpr);
    return -1;
}

/* A paragraph's XML into m. -1 if it holds something we couldn't write back. */
static int model_load(struct model *m, const char *xml, size_t len)
{
    memset(m, 0, sizeof(*m));
    struct xml x;
    xml_init(&x, xml, len);
    if (!xml_child(&x, 0) || !xml_is(&x, "w:p"))
        return -1;
    {                                           /* "<w:p a='b'/>" opens as "<w:p a='b'>" */
        const char *from = x.name.p - 1;
        size_t n = (size_t)(x.p - from);
        while (n && (from[n - 1] == '>' || from[n - 1] == '/' || from[n - 1] == ' '))
            n--;
        struct str s = { 0 };
        add_n(&s, from, n);
        add(&s, ">");
        m->open = done(&s);
    }
    m->ppr = copy("");
    if (!m->open || !m->ppr)
        goto fail;
    while (xml_child(&x, 1)) {
        if (xml_is(&x, "w:pPr")) {
            struct xml_slice s = outer(&x);
            free(m->ppr);
            if (!(m->ppr = copy_n(s.p, (size_t)s.n)))
                goto fail;
        } else if (xml_is(&x, "w:r")) {
            if (load_run(m, &x, ""))
                goto fail;
        } else if (xml_is(&x, "w:hyperlink")) {
            const char *from = x.name.p - 1;
            char *link = copy_n(from, (size_t)(x.p - from));
            int bad = !link || x.closing, d = x.depth;
            while (!bad && xml_child(&x, d)) {
                if (xml_is(&x, "w:r"))
                    bad = load_run(m, &x, link);
                else if (xml_is(&x, "w:proofErr"))
                    skip_element(&x);
                else
                    bad = 1;
            }
            free(link);
            if (bad)
                goto fail;
        } else if (xml_is(&x, "w:bookmarkStart") || xml_is(&x, "w:bookmarkEnd")) {
            struct str *to = xml_is(&x, "w:bookmarkStart") ? &m->before : &m->after;
            struct xml_slice s = outer(&x);
            add_n(to, s.p, (size_t)s.n);
        } else if (xml_is(&x, "w:proofErr")) {
            skip_element(&x);                   /* the spelling checker's marks: Word makes them again */
        } else {
            goto fail;
        }
    }
    if (x.broken || m->before.failed || m->after.failed)
        goto fail;
    return 0;
fail:
    model_free(m);
    return -1;
}

/* A character as XML text. What XML can't hold is left out. */
static void add_xml_char(struct str *s, uint32_t c)
{
    if (c == '&') {
        add(s, "&amp;");
    } else if (c == '<') {
        add(s, "&lt;");
    } else if (c == '>') {
        add(s, "&gt;");
    } else if (c >= 32 && !(c >= 0xd800 && c <= 0xdfff) && c != 0xfffe && c != 0xffff && c <= 0x10ffff) {
        char u[4];
        add_n(s, u, (size_t)text_utf8_put(c, u));
    }
}

static void add_run(struct str *s, const struct model *m, int from, int to)
{
    add(s, "<w:r>");
    add(s, m->fmt[m->f[from]].rpr);
    int text = 0;
    for (int i = from; i < to; i++) {
        uint32_t c = m->ch[i];
        const char *as = c == '\t' ? "<w:tab/>" : c == '\n' ? "<w:br/>" : c == 0x2011 ? "<w:noBreakHyphen/>"
                       : c == 0xad ? "<w:softHyphen/>" : 0;
        if (as) {
            if (text)
                add(s, "</w:t>");
            text = 0;
            add(s, as);
        } else {
            if (!text)
                add(s, "<w:t xml:space=\"preserve\">");
            text = 1;
            add_xml_char(s, c);
        }
    }
    if (text)
        add(s, "</w:t>");
    add(s, "</w:r>");
}

static char *model_xml(const struct model *m)
{
    struct str s = { 0 };
    add(&s, m->open);
    add(&s, m->ppr);
    if (m->before.n)
        add(&s, m->before.v);
    const char *link = "";
    for (int i = 0, j; i < m->n; i = j) {
        j = i + 1;
        while (j < m->n && m->f[j] == m->f[i])
            j++;
        const char *now = m->fmt[m->f[i]].link;
        if (strcmp(now, link)) {
            if (link[0])
                add(&s, "</w:hyperlink>");
            add(&s, now);
            link = now;
        }
        add_run(&s, m, i, j);
    }
    if (link[0])
        add(&s, "</w:hyperlink>");
    if (m->after.n)
        add(&s, m->after.v);
    add(&s, "</w:p>");
    return done(&s);
}

/* The paragraph mark's own looks, as a run's: what an empty paragraph types in. */
static char *mark_rpr(const struct model *m)
{
    char *r = get_child(m->ppr, "w:rPr");
    if (r && (set_rpr(&r, "w:rPrChange", 0) || set_rpr(&r, "w:ins", 0) || set_rpr(&r, "w:del", 0))) {
        free(r);
        return 0;
    }
    return r;
}

/* The look of what's typed at `off`: that of the character before. A link only
 * takes it in the middle. -1 if it can't be made. */
static int typing_fmt(struct model *m, int off)
{
    if (!m->n) {
        char *r = mark_rpr(m);
        int f = r ? fmt_id(m, r, "") : -1;
        free(r);
        return f;
    }
    int like = off > 0 ? off - 1 : 0;
    int in_link = off > 0 && off < m->n && !strcmp(m->fmt[m->f[off - 1]].link, m->fmt[m->f[off]].link);
    const char *link = in_link ? m->fmt[m->f[like]].link : "";
    if (!strcmp(link, m->fmt[m->f[like]].link))
        return m->f[like];
    char *r = copy(m->fmt[m->f[like]].rpr);
    int f = r ? fmt_id(m, r, link) : -1;
    free(r);
    return f;
}

/* --- finding paragraphs --------------------------------------------------------------- */

struct place {
    struct dx_blocks *list;
    int index;
    int top;                            /* the body block it's in */
};

static int find_in(struct dx_blocks *list, int uid, int top, struct place *at)
{
    for (int i = 0; i < list->n; i++) {
        struct dx_block *b = &list->v[i];
        int t = top < 0 ? i : top;
        if (b->uid == uid) {
            *at = (struct place){ list, i, t };
            return 1;
        }
        if (b->kind == DX_TABLE)
            for (int r = 0; r < b->table->nrows; r++)
                for (int c = 0; c < b->table->row[r].ncells; c++)
                    if (find_in(&b->table->row[r].cell[c].blocks, uid, t, at))
                        return 1;
    }
    return 0;
}

static struct dx_block *block_of(const struct docx *d, int uid, struct place *at)
{
    struct place p;
    if (!find_in((struct dx_blocks *)&d->body, uid, -1, &p))
        return 0;
    if (at)
        *at = p;
    return &p.list->v[p.index];
}

const struct dx_block *dx_find(const struct docx *d, int uid)
{
    const struct dx_block *b = block_of(d, uid, 0);
    return b && b->kind == DX_PARA ? b : 0;
}

int dx_length(const struct docx *d, int uid)
{
    const struct dx_block *b = dx_find(d, uid);
    int n = 0;
    for (int r = 0; b && r < b->nruns; r++)
        n += (int)d->run[b->first_run + r].len;
    return n;
}

static const struct dx_run *run_at(const struct docx *d, const struct dx_block *b, int off, int *in)
{
    for (int r = 0; r < b->nruns; r++) {
        const struct dx_run *run = &d->run[b->first_run + r];
        if (off < (int)run->len) {
            *in = off;
            return run;
        }
        off -= (int)run->len;
    }
    return 0;
}

uint32_t dx_char(const struct docx *d, int uid, int off)
{
    const struct dx_block *b = dx_find(d, uid);
    int in = 0;
    const struct dx_run *r = b && off >= 0 ? run_at(d, b, off, &in) : 0;
    return r ? d->text[r->start + (uint32_t)in] : 0;
}

/* --- changes -------------------------------------------------------------------------- */

/* A paragraph as undo keeps it. */
struct snap {
    int uid, src;
    char *xml;                          /* NULL: as it is in the file */
};

enum { PLAIN, TYPING, SPACE, RUBBING };

struct step {
    struct dx_blocks *list;
    int index, top;
    int nbefore, nafter;
    struct snap before[2], after[2];
    struct dx_pos cur_before, cur_after;
    unsigned state_before, state_after;
    int kind;
};

struct dx_edit {
    struct docx *d;
    struct step undo[UNDO_MAX], redo[UNDO_MAX];
    int nundo, nredo;
    unsigned state, saved, states;
    int next_uid;
    /* a Bold (...) waiting for what's typed next */
    struct {
        int uid, off;
        unsigned flags;
        char *rpr;
    } pending;
};

void dx_moved(struct dx_edit *e)
{
    free(e->pending.rpr);
    memset(&e->pending, 0, sizeof(e->pending));
}

static void snaps_free(struct snap *s, int n)
{
    for (int i = 0; i < n; i++)
        free(s[i].xml);
    memset(s, 0, (size_t)n * sizeof(*s));
}

static void step_free(struct step *s)
{
    snaps_free(s->before, s->nbefore);
    snaps_free(s->after, s->nafter);
}

struct dx_edit *dx_edit_new(struct docx *d)
{
    struct dx_edit *e = calloc(1, sizeof(*e));
    if (e) {
        e->d = d;
        e->next_uid = d->uids + 1;
    }
    return e;
}

void dx_edit_free(struct dx_edit *e)
{
    if (!e)
        return;
    while (e->nundo)
        step_free(&e->undo[--e->nundo]);
    while (e->nredo)
        step_free(&e->redo[--e->nredo]);
    dx_moved(e);
    free(e);
}

int dx_can_undo(const struct dx_edit *e) { return e->nundo > 0; }
int dx_can_redo(const struct dx_edit *e) { return e->nredo > 0; }
int dx_dirty(const struct dx_edit *e) { return e->state != e->saved; }
void dx_saved(struct dx_edit *e) { e->saved = e->state; }

/* A block's XML as it now is. */
static const char *xml_of(const struct docx *d, const struct dx_block *b, size_t *len)
{
    if (b->xml) {
        *len = strlen(b->xml);
        return b->xml;
    }
    *len = d->src[b->src].to - d->src[b->src].from;
    return d->doc + d->src[b->src].from;
}

/* The paragraph taken apart, if it may be changed. */
static int open_para(struct dx_edit *e, int uid, struct model *m, struct place *at)
{
    struct docx *d = e->d;
    struct dx_block *b = block_of(d, uid, at);
    if (!b || b->kind != DX_PARA || b->src < 0 || d->cut)
        return DX_NO;
    size_t len;
    const char *xml = xml_of(d, b, &len);
    if (model_load(m, xml, len))
        return DX_NO;
    /* it must hold just the characters that are shown */
    int n = 0, same = 1;
    for (int r = 0; same && r < b->nruns; r++) {
        const struct dx_run *run = &d->run[b->first_run + r];
        for (uint32_t i = 0; same && i < run->len; i++, n++)
            same = n < m->n && m->ch[n] == d->text[run->start + i];
    }
    if (!same || n != m->n) {
        model_free(m);
        return DX_NO;
    }
    return 0;
}

int dx_can_edit(struct dx_edit *e, int uid)
{
    struct model m;
    struct place at;
    if (open_para(e, uid, &m, &at))
        return 0;
    model_free(&m);
    return 1;
}

static int first_in(struct dx_edit *e, const struct dx_blocks *list, int from)
{
    for (int i = from; i < list->n; i++) {
        const struct dx_block *b = &list->v[i];
        if (b->kind == DX_PARA && dx_can_edit(e, b->uid))
            return b->uid;
        if (b->kind == DX_TABLE)
            for (int r = 0; r < b->table->nrows; r++)
                for (int c = 0; c < b->table->row[r].ncells; c++) {
                    int uid = first_in(e, &b->table->row[r].cell[c].blocks, 0);
                    if (uid)
                        return uid;
                }
    }
    return 0;
}

int dx_first_editable(struct dx_edit *e, int from)
{
    return first_in(e, &e->d->body, from < 0 ? 0 : from);
}

static size_t live_text(const struct docx *d, const struct dx_blocks *list)
{
    size_t n = 0;
    for (int i = 0; i < list->n; i++) {
        const struct dx_block *b = &list->v[i];
        if (b->kind == DX_PARA)
            for (int r = 0; r < b->nruns; r++)
                n += d->run[b->first_run + r].len;
        else if (b->kind == DX_TABLE)
            for (int r = 0; r < b->table->nrows; r++)
                for (int c = 0; c < b->table->row[r].ncells; c++)
                    n += live_text(d, &b->table->row[r].cell[c].blocks);
    }
    return n;
}

/* `ndel` blocks at `index` become the paragraphs in `with`. All or nothing. */
static int apply(struct dx_edit *e, struct dx_blocks *list, int index, int ndel, const struct snap *with, int n)
{
    struct docx *d = e->d;
    struct dx_block made[2];
    if (n > 2 || ndel > 2 || index < 0 || index + ndel > list->n)
        return DX_NO;
    int k = 0;
    for (; k < n; k++) {
        size_t len;
        const char *xml = with[k].xml;
        if (xml) {
            len = strlen(xml);
        } else {
            len = d->src[with[k].src].to - d->src[with[k].src].from;
            xml = d->doc + d->src[with[k].src].from;
        }
        char *keep = with[k].xml ? copy(with[k].xml) : 0;
        if ((with[k].xml && !keep) || dx_parse_para(d, xml, len, &made[k])) {
            free(keep);
            goto fail;
        }
        made[k].uid = with[k].uid;
        made[k].src = with[k].src;
        made[k].xml = keep;
    }
    int total = list->n - ndel + n;
    if (total > list->cap) {
        struct dx_block *v = realloc(list->v, (size_t)(total + 16) * sizeof(*v));
        if (!v)
            goto fail;
        list->v = v;
        list->cap = total + 16;
    }
    for (int i = 0; i < ndel; i++)
        free(list->v[index + i].xml);
    memmove(list->v + index + n, list->v + index + ndel, (size_t)(list->n - index - ndel) * sizeof(*list->v));
    memcpy(list->v + index, made, (size_t)n * sizeof(*made));
    list->n = total;
    d->nblocks += n - ndel;
    dx_renumber(d);
    /* typing leaves old copies of the paragraph's text behind */
    if (d->ntext > 100000 && d->ntext / 2 > live_text(d, &d->body))
        dx_compact(d);
    return 0;
fail:
    while (k--)
        free(made[k].xml);
    return DX_MEMORY;
}

static void change_of(const struct dx_edit *e, const struct dx_blocks *list, int index, int top, int old, int now,
                      struct dx_change *ch)
{
    if (list == &e->d->body)
        *ch = (struct dx_change){ index, old, now };
    else
        *ch = (struct dx_change){ top, 1, 1 };     /* in a table: it's laid out again, whole */
}

/* Replace `ndel` paragraphs at `at` by `n` new XML ones (taken over), as one step
 * to undo. The first `ndel` of the new ones keep the old uids and sources. */
static int commit(struct dx_edit *e, struct place at, int ndel, char **xml, int n, const int *src, struct dx_pos before,
                  struct dx_pos *cur, int new_cursor_in, int new_cursor_off, int kind, struct dx_change *ch)
{
    struct step s = { .list = at.list, .index = at.index, .top = at.top, .nbefore = ndel, .nafter = n,
                      .cur_before = before, .state_before = e->state, .kind = kind };
    int err = 0;
    for (int i = 0; i < ndel; i++) {
        const struct dx_block *b = &at.list->v[at.index + i];
        s.before[i] = (struct snap){ b->uid, b->src, b->xml ? copy(b->xml) : 0 };
        if (b->xml && !s.before[i].xml)
            err = DX_MEMORY;
    }
    for (int i = 0; i < n; i++) {
        s.after[i] = (struct snap){ i < ndel ? s.before[i].uid : e->next_uid++, src[i], xml[i] };
        if (!xml[i])
            err = DX_MEMORY;
        xml[i] = 0;
    }
    if (!err)
        err = apply(e, at.list, at.index, ndel, s.after, n);
    if (err) {
        step_free(&s);
        return err;
    }
    s.cur_after = (struct dx_pos){ s.after[new_cursor_in].uid, new_cursor_off };
    *cur = s.cur_after;
    s.state_after = e->state = ++e->states;
    change_of(e, at.list, at.index, at.top, ndel, n, ch);
    while (e->nredo)
        step_free(&e->redo[--e->nredo]);
    /* a word typed, or rubbed out, is one step */
    struct step *last = e->nundo ? &e->undo[e->nundo - 1] : 0;
    int goes_on = last && (kind == RUBBING ? last->kind == RUBBING
                         : kind == SPACE ? last->kind == TYPING || last->kind == SPACE : last->kind == TYPING);
    if (kind != PLAIN && goes_on && ndel == 1 && n == 1 && last->nafter == 1 &&
        last->after[0].uid == s.after[0].uid && last->state_after == s.state_before && last->state_after != e->saved &&
        last->cur_after.uid == before.uid && last->cur_after.off == before.off) {
        free(last->after[0].xml);
        last->after[0].xml = s.after[0].xml;
        s.after[0].xml = 0;
        last->cur_after = s.cur_after;
        last->state_after = s.state_after;
        last->kind = kind;
        step_free(&s);
        return 0;
    }
    if (e->nundo == UNDO_MAX) {
        step_free(&e->undo[0]);
        memmove(e->undo, e->undo + 1, (UNDO_MAX - 1) * sizeof(e->undo[0]));
        e->nundo--;
    }
    e->undo[e->nundo++] = s;
    return 0;
}

/* One paragraph written back from its model. */
static int commit_one(struct dx_edit *e, struct place at, struct model *m, struct dx_pos before, int off, int kind,
                      struct dx_pos *cur, struct dx_change *ch)
{
    char *xml[1] = { model_xml(m) };
    int src[1] = { at.list->v[at.index].src };
    model_free(m);
    int err = commit(e, at, 1, xml, 1, src, before, cur, 0, off, kind, ch);
    free(xml[0]);
    return err;
}

static int restore(struct dx_edit *e, struct step *s, int back, struct dx_pos *cur, struct dx_change *ch)
{
    int ndel = back ? s->nafter : s->nbefore, n = back ? s->nbefore : s->nafter;
    int err = apply(e, s->list, s->index, ndel, back ? s->before : s->after, n);
    if (err)
        return err;
    *cur = back ? s->cur_before : s->cur_after;
    e->state = back ? s->state_before : s->state_after;
    change_of(e, s->list, s->index, s->top, ndel, n, ch);
    return 0;
}

int dx_undo(struct dx_edit *e, struct dx_pos *cur, struct dx_change *ch)
{
    if (!e->nundo)
        return DX_NO;
    int err = restore(e, &e->undo[e->nundo - 1], 1, cur, ch);
    if (!err) {
        e->redo[e->nredo++] = e->undo[--e->nundo];
        e->redo[e->nredo - 1].kind = PLAIN;
        dx_moved(e);
    }
    return err;
}

int dx_redo(struct dx_edit *e, struct dx_pos *cur, struct dx_change *ch)
{
    if (!e->nredo)
        return DX_NO;
    int err = restore(e, &e->redo[e->nredo - 1], 0, cur, ch);
    if (!err) {
        e->undo[e->nundo++] = e->redo[--e->nredo];
        dx_moved(e);
    }
    return err;
}

int dx_replace(struct dx_edit *e, int uid, int from, int to, const uint32_t *ins, int nins, struct dx_pos *cur,
               struct dx_change *ch)
{
    struct model m;
    struct place at;
    int err = open_para(e, uid, &m, &at);
    if (err)
        return err;
    if (from < 0 || to < from || to > m.n || (from == to && !nins)) {
        model_free(&m);
        return DX_NO;
    }
    int f;
    if (nins && e->pending.rpr && e->pending.uid == uid && e->pending.off == from && from == to)
        f = fmt_id(&m, e->pending.rpr, "");
    else if (nins && to > from) {               /* typing over a selection takes its look */
        f = m.f[from];
    } else {
        f = nins ? typing_fmt(&m, from) : 0;
    }
    if (f < 0 || model_splice(&m, from, to - from, ins, nins, f)) {
        model_free(&m);
        return DX_MEMORY;
    }
    int kind = PLAIN;
    struct dx_pos before = { uid, to };
    if (from == to && nins == 1)
        kind = ins[0] == '\n' ? PLAIN : ins[0] == ' ' ? SPACE : TYPING;
    else if (!nins && to - from == 1)
        kind = RUBBING;
    dx_moved(e);
    return commit_one(e, at, &m, before, from + nins, kind, cur, ch);
}

int dx_list_of(const struct docx *d, int uid)
{
    const struct dx_block *b = dx_find(d, uid);
    return b ? dx_list_kind((struct docx *)d, b->num, b->level) : 0;
}

/* Copies m's characters [from, to), and their looks, onto the end of `into`. */
static int move_chars(struct model *into, const struct model *m, int from, int to)
{
    for (int i = from; i < to; i++) {
        int f = fmt_id(into, m->fmt[m->f[i]].rpr, m->fmt[m->f[i]].link);
        if (f < 0 || model_splice(into, into->n, 0, &m->ch[i], 1, f))
            return -1;
    }
    return 0;
}

int dx_enter(struct dx_edit *e, int uid, int from, int to, struct dx_pos *cur, struct dx_change *ch)
{
    struct model m, head = { 0 }, tail = { 0 };
    struct place at;
    int err = open_para(e, uid, &m, &at);
    if (err)
        return err;
    if (from < 0 || to < from || to > m.n) {
        model_free(&m);
        return DX_NO;
    }
    if (!m.n && dx_list_of(e->d, uid)) {
        model_free(&m);
        return dx_list(e, uid, 0, cur, ch);
    }
    int heading = at.list->v[at.index].style, src_at = at.list->v[at.index].src;
    int typed = typing_fmt(&m, from);
    err = DX_MEMORY;
    head.open = copy(m.open);
    head.ppr = copy(m.ppr);
    tail.open = copy("<w:p>");                  /* no ids: two paragraphs mustn't share them */
    tail.ppr = copy(m.ppr);
    if (m.before.n)
        add(&head.before, m.before.v);
    if (m.after.n)
        add(&tail.after, m.after.v);
    if (typed < 0 || !head.open || !head.ppr || !tail.open || !tail.ppr || head.before.failed || tail.after.failed ||
        move_chars(&head, &m, 0, from) || move_chars(&tail, &m, to, m.n) ||
        set_ppr(&head.ppr, "w:sectPr", 0) ||     /* a section ends after the second half */
        set_ppr(&tail.ppr, "w:pageBreakBefore", 0))
        goto out;
    if (!tail.n) {
        if (heading) {                          /* after a heading comes ordinary text */
            if (set_ppr(&tail.ppr, "w:pStyle", 0) || set_ppr(&tail.ppr, "w:rPr", 0))
                goto out;
        } else if (m.fmt[typed].rpr[0]) {       /* the new line types as this one did */
            if (set_ppr(&tail.ppr, "w:rPr", m.fmt[typed].rpr))
                goto out;
        }
    }
    if (!head.n && !head.ppr[0] && m.fmt[typed].rpr[0] && set_ppr(&head.ppr, "w:rPr", m.fmt[typed].rpr))
        goto out;
    {
        char *xml[2] = { model_xml(&head), model_xml(&tail) };
        int src[2] = { src_at, src_at };
        struct dx_pos before = { uid, to };
        dx_moved(e);
        err = commit(e, at, 1, xml, 2, src, before, cur, 1, 0, PLAIN, ch);
        free(xml[0]);
        free(xml[1]);
    }
out:
    model_free(&m);
    model_free(&head);
    model_free(&tail);
    return err;
}

/* The paragraph at `at.index + 1` onto the end of the one at `at.index`. */
static int join_at(struct dx_edit *e, struct place at, struct dx_pos before, struct dx_pos *cur, struct dx_change *ch)
{
    if (at.index < 0 || at.index + 1 >= at.list->n || at.list->v[at.index].kind != DX_PARA ||
        at.list->v[at.index + 1].kind != DX_PARA)
        return DX_NO;
    int first = at.list->v[at.index].uid, second = at.list->v[at.index + 1].uid;
    struct model a, b;
    struct place unused;
    int err = open_para(e, second, &b, &unused);
    if (err)
        return err;
    if (open_para(e, first, &a, &unused)) {
        /* what's above can't be changed: an empty line under it can still go */
        int empty = !b.n && !has_child(b.ppr, "w:sectPr");
        model_free(&b);
        if (!empty)
            return DX_NO;
        struct place gone = at;
        gone.index++;
        dx_moved(e);
        err = commit(e, gone, 1, 0, 0, 0, before, &(struct dx_pos){ 0 }, 0, 0, PLAIN, ch);
        if (!err) {
            *cur = (struct dx_pos){ first, dx_length(e->d, first) };
            e->undo[e->nundo - 1].cur_after = *cur;
        }
        return err;
    }
    int join = a.n;
    err = DX_NO;
    if (has_child(a.ppr, "w:sectPr"))
        goto out;                               /* a new section starts between them */
    err = DX_MEMORY;
    if (!a.n) {                                 /* nothing above: the second keeps its own settings */
        char *keep = copy(b.ppr);
        if (!keep)
            goto out;
        free(a.ppr);
        a.ppr = keep;
    } else {
        char *sect = get_child(b.ppr, "w:sectPr");
        int bad = !sect || (sect[0] && set_ppr(&a.ppr, "w:sectPr", sect));
        free(sect);
        if (bad)
            goto out;
    }
    if (move_chars(&a, &b, 0, b.n))
        goto out;
    if (b.before.n)
        add(&a.before, b.before.v);
    if (b.after.n)
        add(&a.after, b.after.v);
    if (a.before.failed || a.after.failed)
        goto out;
    {
        char *xml[1] = { model_xml(&a) };
        int src[1] = { at.list->v[at.index].src };
        /* both old ones go; the one left keeps the first's uid and place in the file */
        dx_moved(e);
        err = commit(e, at, 2, xml, 1, src, before, cur, 0, join, PLAIN, ch);
        free(xml[0]);
    }
out:
    model_free(&a);
    model_free(&b);
    return err;
}

int dx_join(struct dx_edit *e, int uid, struct dx_pos *cur, struct dx_change *ch)
{
    struct place at;
    if (!block_of(e->d, uid, &at) || !dx_can_edit(e, uid))
        return DX_NO;
    if (dx_list_of(e->d, uid))
        return dx_list(e, uid, 0, cur, ch);
    at.index--;
    return join_at(e, at, (struct dx_pos){ uid, 0 }, cur, ch);
}

int dx_join_next(struct dx_edit *e, int uid, struct dx_pos *cur, struct dx_change *ch)
{
    struct place at;
    if (!block_of(e->d, uid, &at) || !dx_can_edit(e, uid))
        return DX_NO;
    return join_at(e, at, (struct dx_pos){ uid, dx_length(e->d, uid) }, cur, ch);
}

/* --- bold, italic, underline ---------------------------------------------------------- */

static unsigned flags_at(const struct docx *d, const struct dx_block *b, int off)
{
    int in = 0;
    const struct dx_run *r = run_at(d, b, off, &in);
    return r ? r->flags : 0;
}

unsigned dx_flags(struct dx_edit *e, int uid, int from, int to)
{
    const struct dx_block *b = dx_find(e->d, uid);
    if (!b)
        return 0;
    if (to > from) {                            /* what all of the selection has */
        unsigned all = ~0u;
        for (int i = from; i < to; i++)
            all &= flags_at(e->d, b, i);
        return all;
    }
    if (e->pending.rpr && e->pending.uid == uid && e->pending.off == from)
        return e->pending.flags;
    return flags_at(e->d, b, from > 0 ? from - 1 : 0);
}

/* Turns `flag` on or off in a run's settings. Off is said outright, since the style may turn it on. */
static int rpr_flag(char **rpr, int flag, int want)
{
    if (flag == RUN_UNDERLINE)
        return set_rpr(rpr, "w:u", want ? "<w:u w:val=\"single\"/>" : "<w:u w:val=\"none\"/>");
    const char *a = flag == RUN_BOLD ? "w:b" : "w:i", *b = flag == RUN_BOLD ? "w:bCs" : "w:iCs";
    char on_a[24], on_b[24];
    snprintf(on_a, sizeof(on_a), want ? "<%s/>" : "<%s w:val=\"0\"/>", a);
    snprintf(on_b, sizeof(on_b), want ? "<%s/>" : "<%s w:val=\"0\"/>", b);
    return set_rpr(rpr, a, on_a) || set_rpr(rpr, b, on_b);
}

static int word_char(uint32_t c)
{
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= 0xc0 && c < 0x2000);
}

int dx_toggle(struct dx_edit *e, int uid, int from, int to, int flag, struct dx_pos *cur, struct dx_change *ch)
{
    struct model m;
    struct place at;
    int err = open_para(e, uid, &m, &at);
    if (err)
        return err;
    if (from < 0 || to < from || to > m.n) {
        model_free(&m);
        return DX_NO;
    }
    int keep = to;
    *ch = (struct dx_change){ -1, 0, 0 };
    if (from == to && from > 0 && from < m.n && word_char(m.ch[from - 1]) && word_char(m.ch[from])) {
        while (from > 0 && word_char(m.ch[from - 1]))
            from--;
        while (to < m.n && word_char(m.ch[to]))
            to++;
    }
    if (from == to) {                           /* for what's typed next */
        unsigned now = dx_flags(e, uid, from, from);
        char *rpr = 0;
        if (e->pending.rpr && e->pending.uid == uid && e->pending.off == from) {
            rpr = copy(e->pending.rpr);
        } else {
            int f = typing_fmt(&m, from);
            rpr = f >= 0 ? copy(m.fmt[f].rpr) : 0;
        }
        model_free(&m);
        if (!rpr || rpr_flag(&rpr, flag, !(now & (unsigned)flag))) {
            free(rpr);
            return DX_MEMORY;
        }
        dx_moved(e);
        e->pending.uid = uid;
        e->pending.off = from;
        e->pending.flags = now ^ (unsigned)flag;
        e->pending.rpr = rpr;
        *cur = (struct dx_pos){ uid, from };
        return 0;
    }
    int want = !(dx_flags(e, uid, from, to) & (unsigned)flag);
    for (int i = from; i < to;) {
        int old = m.f[i], j = i + 1;
        while (j < to && m.f[j] == old)
            j++;
        char *rpr = copy(m.fmt[old].rpr), *link = copy(m.fmt[old].link);
        int f = rpr && link && !rpr_flag(&rpr, flag, want) ? fmt_id(&m, rpr, link) : -1;
        free(rpr);
        free(link);
        if (f < 0) {
            model_free(&m);
            return DX_MEMORY;
        }
        for (; i < j; i++)
            m.f[i] = (uint16_t)f;
    }
    dx_moved(e);
    return commit_one(e, at, &m, (struct dx_pos){ uid, keep }, keep, PLAIN, cur, ch);
}

/* --- parts the document may be missing ------------------------------------------------ */

/* `snippet` into the part's root element: before `before` if it's there, else
 * last. The new text, or NULL. */
static char *insert_in(const char *part, const char *root, const char *snippet, const char *before)
{
    const char *at = before ? strstr(part, before) : 0;
    char end[48];
    snprintf(end, sizeof(end), "</%s>", root);
    if (!at) {
        const char *p = part, *next;
        while ((next = strstr(p, end)))
            at = next, p = next + 1;
    }
    struct str s = { 0 };
    if (at) {
        add_n(&s, part, (size_t)(at - part));
        add(&s, snippet);
        add(&s, at);
    } else {                                    /* "<root .../>" */
        char start[48];
        snprintf(start, sizeof(start), "<%s", root);
        const char *r = strstr(part, start), *close = r ? strchr(r, '>') : 0;
        if (!close || close[-1] != '/')
            return 0;
        add_n(&s, part, (size_t)(close - 1 - part));
        add(&s, ">");
        add(&s, snippet);
        add(&s, end);
        add(&s, close + 1);
    }
    return done(&s);
}

static int part_add(struct docx *d, int which, const char *root, const char *snippet, const char *before)
{
    char *text = dx_part_text(d, which);
    char *now = text ? insert_in(text, root, snippet, before) : 0;
    free(text);
    if (!now)
        return -1;
    dx_part_set(d, which, now);
    return 0;
}

/* Says that the document has a part, in the two lists a .docx keeps. */
static int register_part(struct docx *d, const char *file, const char *kind)
{
    char *rels = dx_part_text(d, DX_RELS);
    if (!rels) {
        rels = copy(HEAD "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
                    "</Relationships>");
        if (!rels)
            return -1;
        char *keep = copy(rels);
        if (!keep) {
            free(rels);
            return -1;
        }
        dx_part_set(d, DX_RELS, keep);
    }
    char target[48];
    snprintf(target, sizeof(target), "Target=\"%s\"", file);
    int listed = strstr(rels, target) != 0;
    free(rels);
    char line[256];
    if (!listed) {
        snprintf(line, sizeof(line), "<Relationship Id=\"rIdLiteSuite%s\" Type=\"" REL_TYPE "%s\" Target=\"%s\"/>", kind,
                 kind, file);
        if (part_add(d, DX_RELS, "Relationships", line, 0))
            return -1;
    }
    char *types = dx_part_text(d, DX_TYPES);
    if (!types)
        return -1;
    char name[64];
    snprintf(name, sizeof(name), "PartName=\"/word/%s\"", file);
    listed = strstr(types, name) != 0;
    free(types);
    if (listed)
        return 0;
    snprintf(line, sizeof(line), "<Override PartName=\"/word/%s\" ContentType=\"" WORD_TYPE "%s+xml\"/>", file, kind);
    return part_add(d, DX_TYPES, "Types", line, 0);
}

/* A part to add to: the document's, or a new empty one. */
static int need_part(struct docx *d, int which, const char *root, const char *file, const char *kind)
{
    char *text = dx_part_text(d, which);
    if (!text) {
        struct str s = { 0 };
        add(&s, HEAD "<");
        add(&s, root);
        add(&s, " xmlns:w=\"" W_NS "\"></");
        add(&s, root);
        add(&s, ">");
        char *made = done(&s);
        if (!made)
            return -1;
        dx_part_set(d, which, made);
    }
    free(text);
    return register_part(d, file, kind);
}

static const char *const heading_style[2] = {
    "<w:pPr><w:keepNext/><w:spacing w:before=\"240\" w:after=\"80\"/><w:outlineLvl w:val=\"0\"/></w:pPr>"
    "<w:rPr><w:b/><w:bCs/><w:color w:val=\"2E74B5\"/><w:sz w:val=\"32\"/><w:szCs w:val=\"32\"/></w:rPr>",
    "<w:pPr><w:keepNext/><w:spacing w:before=\"160\" w:after=\"80\"/><w:outlineLvl w:val=\"1\"/></w:pPr>"
    "<w:rPr><w:b/><w:bCs/><w:color w:val=\"2E74B5\"/><w:sz w:val=\"26\"/><w:szCs w:val=\"26\"/></w:rPr>",
};

/* The id of the style for that heading: the document's own, or one we add. */
static int heading_id(struct docx *d, int level, char *id, int room)
{
    char name[16];
    snprintf(name, sizeof(name), "heading %d", level);
    if (dx_style_named(d, name, id, room))
        return strpbrk(id, "\"<>&") ? -1 : 0;
    if (need_part(d, DX_STYLES, "w:styles", "styles.xml", "styles"))
        return -1;
    snprintf(id, (size_t)room, "Heading%d", level);
    for (int n = 2; dx_style_exists(d, id) && n < 20; n++)
        snprintf(id, (size_t)room, "LiteHeading%d_%d", level, n);
    char normal[64], based[180] = "";
    if (dx_style_named(d, "Normal", normal, sizeof(normal)) && !strpbrk(normal, "\"<>&"))
        snprintf(based, sizeof(based), "<w:basedOn w:val=\"%s\"/><w:next w:val=\"%s\"/>", normal, normal);
    char style[900];
    snprintf(style, sizeof(style),
             "<w:style w:type=\"paragraph\" w:styleId=\"%s\"><w:name w:val=\"%s\"/>%s<w:qFormat/>%s</w:style>", id,
             name, based, heading_style[level - 1]);
    if (part_add(d, DX_STYLES, "w:styles", style, 0))
        return -1;
    return dx_style_exists(d, id) ? 0 : -1;
}

int dx_heading(struct dx_edit *e, int uid, int level, struct dx_pos *cur, struct dx_change *ch)
{
    struct model m;
    struct place at;
    int err = open_para(e, uid, &m, &at);
    if (err)
        return err;
    char id[64], style[96];
    if (level < 0 || level > 2 || (level && heading_id(e->d, level, id, sizeof(id)))) {
        model_free(&m);
        return DX_NO;
    }
    if (level)
        snprintf(style, sizeof(style), "<w:pStyle w:val=\"%s\"/>", id);
    if (set_ppr(&m.ppr, "w:pStyle", level ? style : 0)) {
        model_free(&m);
        return DX_MEMORY;
    }
    int off = cur->uid == uid && cur->off <= m.n ? cur->off : m.n;
    dx_moved(e);
    return commit_one(e, at, &m, (struct dx_pos){ uid, off }, off, PLAIN, cur, ch);
}

/* A new list of bullets or numbers in numbering.xml: its numId, or 0. */
static int new_list(struct docx *d, int kind)
{
    if (need_part(d, DX_NUMBERING, "w:numbering", "numbering.xml", "numbering"))
        return 0;
    int abstract, num;
    dx_list_ids(d, &abstract, &num);
    abstract++;
    num++;
    static const char *const formats[3] = { "decimal", "lowerLetter", "lowerRoman" };
    static const char *const texts[3] = { "%1.", "%2)", "%3." };
    struct str s = { 0 };
    char line[400];
    snprintf(line, sizeof(line), "<w:abstractNum w:abstractNumId=\"%d\"><w:multiLevelType w:val=\"hybridMultilevel\"/>",
             abstract);
    add(&s, line);
    for (int i = 0; i < 3; i++) {
        snprintf(line, sizeof(line),
                 "<w:lvl w:ilvl=\"%d\"><w:start w:val=\"1\"/><w:numFmt w:val=\"%s\"/><w:lvlText w:val=\"%s\"/>"
                 "<w:lvlJc w:val=\"left\"/><w:pPr><w:ind w:left=\"%d\" w:hanging=\"360\"/></w:pPr></w:lvl>",
                 i, kind == 1 ? "bullet" : formats[i], kind == 1 ? "\xe2\x80\xa2" : texts[i], 720 * (i + 1));
        add(&s, line);
    }
    add(&s, "</w:abstractNum>");
    char *a = done(&s);
    if (!a)
        return 0;
    /* Word wants every abstractNum before the first num */
    char *text = dx_part_text(d, DX_NUMBERING);
    const char *first = !text ? 0 : strstr(text, "<w:num ") ? "<w:num " : strstr(text, "<w:numIdMacAtCleanup")
                                                              ? "<w:numIdMacAtCleanup" : 0;
    int bad = !text || part_add(d, DX_NUMBERING, "w:numbering", a, first);
    free(text);
    free(a);
    snprintf(line, sizeof(line), "<w:num w:numId=\"%d\"><w:abstractNumId w:val=\"%d\"/></w:num>", num, abstract);
    if (bad || part_add(d, DX_NUMBERING, "w:numbering", line, "<w:numIdMacAtCleanup"))
        return 0;
    return dx_list_kind(d, num, 0) == kind ? num : 0;
}

int dx_list(struct dx_edit *e, int uid, int kind, struct dx_pos *cur, struct dx_change *ch)
{
    struct docx *d = e->d;
    struct model m;
    struct place at;
    int err = open_para(e, uid, &m, &at);
    if (err)
        return err;
    if (kind < 0 || kind > 2) {
        model_free(&m);
        return DX_NO;
    }
    char numpr[128] = "";
    if (kind) {
        const struct dx_block *b = &at.list->v[at.index];
        int level = b->num ? b->level : 0, num = 0;
        /* carry on the list next to it, if it's the same kind */
        for (int step = -1; step <= 1 && !num; step += 2) {
            int i = at.index + step;
            if (i >= 0 && i < at.list->n && at.list->v[i].kind == DX_PARA &&
                dx_list_kind(d, at.list->v[i].num, level) == kind)
                num = at.list->v[i].num;
        }
        if (!num)
            num = new_list(d, kind);
        if (!num) {
            model_free(&m);
            return DX_NO;
        }
        snprintf(numpr, sizeof(numpr), "<w:numPr><w:ilvl w:val=\"%d\"/><w:numId w:val=\"%d\"/></w:numPr>", level, num);
    }
    if (set_ppr(&m.ppr, "w:numPr", kind ? numpr : 0)) {
        model_free(&m);
        return DX_MEMORY;
    }
    if (!kind) {                                /* a style may put it in a list: say it isn't in one */
        char *xml = model_xml(&m);
        struct dx_block probe;
        int listed = xml && !dx_parse_para(d, xml, strlen(xml), &probe) && probe.num > 0;
        free(xml);
        if (listed && set_ppr(&m.ppr, "w:numPr", "<w:numPr><w:ilvl w:val=\"0\"/><w:numId w:val=\"0\"/></w:numPr>")) {
            model_free(&m);
            return DX_MEMORY;
        }
    }
    int off = cur->uid == uid && cur->off <= m.n ? cur->off : 0;
    dx_moved(e);
    return commit_one(e, at, &m, (struct dx_pos){ uid, off }, off, PLAIN, cur, ch);
}

/* --- saving --------------------------------------------------------------------------- */

struct found {
    const struct dx_block **v;
    int n, cap, failed;
};

static void collect(const struct dx_blocks *list, struct found *f)
{
    for (int i = 0; i < list->n; i++) {
        const struct dx_block *b = &list->v[i];
        if (b->kind == DX_PARA && b->src >= 0) {
            if (f->n == f->cap) {
                int cap = f->cap ? f->cap * 2 : 256;
                const struct dx_block **v = realloc(f->v, (size_t)cap * sizeof(*v));
                if (!v) {
                    f->failed = 1;
                    return;
                }
                f->v = v;
                f->cap = cap;
            }
            f->v[f->n++] = b;
        } else if (b->kind == DX_TABLE) {
            for (int r = 0; r < b->table->nrows; r++)
                for (int c = 0; c < b->table->row[r].ncells; c++)
                    collect(&b->table->row[r].cell[c].blocks, f);
        }
    }
}

/* word/document.xml: the file's, with the changed paragraphs in their places. */
static char *document_xml(const struct docx *d)
{
    struct found f = { 0 };
    collect(&d->body, &f);
    struct str s = { 0 };
    size_t done_to = 0;
    int k = 0;
    for (int i = 0; i < d->nsrc && !f.failed; i++) {
        int first = k;
        while (k < f.n && f.v[k]->src == i)
            k++;
        if (k - first == 1 && !f.v[first]->xml)
            continue;                           /* as it was: goes along with what's around it */
        add_n(&s, d->doc + done_to, d->src[i].from - done_to);
        for (int j = first; j < k; j++) {
            size_t len;
            const char *xml = xml_of(d, f.v[j], &len);
            add_n(&s, xml, len);
        }
        done_to = d->src[i].to;
    }
    add_n(&s, d->doc + done_to, d->doc_len - done_to);
    int all = !f.failed && k == f.n;            /* every paragraph found its place */
    free(f.v);
    if (!all)
        s.failed = 1;
    return done(&s);
}

/* A number that depends on every character of every paragraph, in order. */
static uint64_t text_sum(const struct docx *d, const struct dx_blocks *list, uint64_t h)
{
    for (int i = 0; i < list->n; i++) {
        const struct dx_block *b = &list->v[i];
        if (b->kind == DX_PARA) {
            for (int r = 0; r < b->nruns; r++) {
                const struct dx_run *run = &d->run[b->first_run + r];
                for (uint32_t k = 0; k < run->len; k++)
                    h = (h ^ d->text[run->start + k]) * 1099511628211ull;
            }
            h = (h ^ 0x110000) * 1099511628211ull;
        } else if (b->kind == DX_TABLE) {
            for (int r = 0; r < b->table->nrows; r++)
                for (int c = 0; c < b->table->row[r].ncells; c++)
                    h = text_sum(d, &b->table->row[r].cell[c].blocks, h);
        }
    }
    return h;
}

uint8_t *dx_save(struct dx_edit *e, size_t *len)
{
    struct docx *d = e->d;
    if (d->cut)
        return 0;
    char *doc = document_xml(d);
    if (!doc)
        return 0;
    struct zip_change change[1 + DX_PARTS] = { { "word/document.xml", (const uint8_t *)doc, strlen(doc) } };
    int n = 1;
    for (int i = 0; i < DX_PARTS; i++)
        if (d->part[i])
            change[n++] = (struct zip_change){ dx_part_names[i], (const uint8_t *)d->part[i], strlen(d->part[i]) };
    uint8_t *out = zip_write(&d->zip, change, n, len);
    free(doc);
    if (!out)
        return 0;
    /* read it back before anyone trusts it */
    uint8_t *again = malloc(*len);
    const char *why = 0;
    struct docx *check = 0;
    if (again) {
        memcpy(again, out, *len);
        check = docx_open(again, *len, &why);
    }
    int same = check && text_sum(check, &check->body, 1469598103934665603ull) ==
                            text_sum(d, &d->body, 1469598103934665603ull);
    docx_close(check);
    if (!same) {
        free(out);
        return 0;
    }
    return out;
}

/* --- a new document ------------------------------------------------------------------- */

uint8_t *dx_blank(size_t *len)
{
    static const char types[] =
        HEAD "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
        "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
        "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
        "<Override PartName=\"/word/document.xml\" ContentType=\"" WORD_TYPE "document.main+xml\"/>"
        "<Override PartName=\"/word/styles.xml\" ContentType=\"" WORD_TYPE "styles+xml\"/>"
        "<Override PartName=\"/word/numbering.xml\" ContentType=\"" WORD_TYPE "numbering+xml\"/>"
        "</Types>";
    static const char root_rels[] =
        HEAD "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"" REL_TYPE "officeDocument\" Target=\"word/document.xml\"/>"
        "</Relationships>";
    static const char doc_rels[] =
        HEAD "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"" REL_TYPE "styles\" Target=\"styles.xml\"/>"
        "<Relationship Id=\"rId2\" Type=\"" REL_TYPE "numbering\" Target=\"numbering.xml\"/>"
        "</Relationships>";
    static const char document[] =
        HEAD "<w:document xmlns:w=\"" W_NS "\" xmlns:r=\"" R_NS "\"><w:body><w:p/>"
        "<w:sectPr><w:pgSz w:w=\"11906\" w:h=\"16838\"/><w:pgMar w:top=\"1440\" w:right=\"1440\" w:bottom=\"1440\" "
        "w:left=\"1440\" w:header=\"708\" w:footer=\"708\" w:gutter=\"0\"/></w:sectPr></w:body></w:document>";
    static const char numbering[] = HEAD "<w:numbering xmlns:w=\"" W_NS "\"></w:numbering>";
    char styles[3000];
    snprintf(styles, sizeof(styles),
             HEAD "<w:styles xmlns:w=\"" W_NS "\"><w:docDefaults><w:rPrDefault><w:rPr>"
             "<w:rFonts w:ascii=\"Calibri\" w:hAnsi=\"Calibri\" w:cs=\"Calibri\"/><w:sz w:val=\"22\"/>"
             "<w:szCs w:val=\"22\"/></w:rPr></w:rPrDefault><w:pPrDefault><w:pPr>"
             "<w:spacing w:after=\"160\" w:line=\"259\" w:lineRule=\"auto\"/></w:pPr></w:pPrDefault></w:docDefaults>"
             "<w:style w:type=\"paragraph\" w:default=\"1\" w:styleId=\"Normal\"><w:name w:val=\"Normal\"/><w:qFormat/>"
             "</w:style>"
             "<w:style w:type=\"paragraph\" w:styleId=\"Heading1\"><w:name w:val=\"heading 1\"/>"
             "<w:basedOn w:val=\"Normal\"/><w:next w:val=\"Normal\"/><w:qFormat/>%s</w:style>"
             "<w:style w:type=\"paragraph\" w:styleId=\"Heading2\"><w:name w:val=\"heading 2\"/>"
             "<w:basedOn w:val=\"Normal\"/><w:next w:val=\"Normal\"/><w:qFormat/>%s</w:style>"
             "</w:styles>",
             heading_style[0], heading_style[1]);
    struct zip_change part[6] = {
        { "[Content_Types].xml", (const uint8_t *)types, sizeof(types) - 1 },
        { "_rels/.rels", (const uint8_t *)root_rels, sizeof(root_rels) - 1 },
        { "word/document.xml", (const uint8_t *)document, sizeof(document) - 1 },
        { "word/_rels/document.xml.rels", (const uint8_t *)doc_rels, sizeof(doc_rels) - 1 },
        { "word/styles.xml", (const uint8_t *)styles, strlen(styles) },
        { "word/numbering.xml", (const uint8_t *)numbering, sizeof(numbering) - 1 },
    };
    return zip_write(0, part, 6, len);
}

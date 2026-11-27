/* Laying a Word document out and drawing it (page.h).
 *
 * The layout is a list of things to draw, each with its place, grouped by the
 * document's top blocks so that drawing only looks at those on screen, and a
 * change only lays its own block out again. A group's places are from its own
 * top. Paragraphs that may be changed also keep where their lines are. Text is
 * drawn from one 64 px face per style, shrunk to the size wanted (and kept). */
#include "page.h"
#include "apps/files/image.h"
#include "kernel/text.h"

#include <stdlib.h>
#include <string.h>

extern const struct text_face doc_faces[4];     /* regular, bold, italic, bold italic */

#define MASTER 64
#define PX_MIN 14
#define PX_MAX 64
#define TEXT_PX_MIN 20
#define SIDE 28                     /* the paper's margins */
#define TAB 96
#define CELL_PAD 8
#define INK 0x1c1c1cu
#define LINE_GREY 0xa8a8a8u
#define PICTURE_LIMIT (8u * 1000 * 1000)    /* pixels kept, over all pictures */
#define PICTURE_BYTES (20u * 1024 * 1024)

/* Drawn in this order, so that a cell's fill, made after its text, is still under it. */
enum { IT_FILL, IT_BACK, IT_LINE, IT_TEXT, IT_LABEL, IT_IMAGE, IT_NOTE };

struct item {
    uint8_t kind, face, px;
    uint16_t flags;
    int x, y, w, h;                 /* IT_TEXT, IT_LABEL: y is the glyphs' line top, x in 1/64 px */
    uint32_t colour;
    uint32_t start, len;            /* IT_TEXT: in docx.text; IT_IMAGE: start is the picture */
    const char *str;                /* IT_NOTE */
    char label[24];                 /* IT_LABEL (UTF-8) */
};

/* A line of a paragraph that may be changed. */
struct line_at {
    int uid;
    int from, to;                   /* its characters, in the paragraph's own count */
    int x64, origin64;              /* where its text starts; what tabs count from */
    int y, h;
    int left, right;                /* the room it was laid in */
    int shrink_by;
};

struct group {
    struct item *item;
    int n, cap;
    struct line_at *line;
    int nline, cap_line;
    int y0, y1;
    uint32_t labels;                /* its list numbers, as laid out */
};

struct picture {
    uint32_t *px;
    int w, h;
    int tried;
};

struct scaled {
    int16_t x, y;
    uint16_t w, h;
    uint8_t cov[];
};

struct page_layout {
    const struct docx *d;
    int width, height;
    struct group *group;
    int ngroup, cap_group;
    struct group *now;              /* the one being laid out */
    int generation;                 /* the document's text, as the items point into it */
    struct picture *picture;
    unsigned picture_pixels;
    struct scaled **cache[4][PX_MAX - PX_MIN + 1];
    void (*busy)(void);
    int ticks, failed;
};

/* --- characters ----------------------------------------------------------------------- */

/* The byte that draws cp: 0 for what takes no room. */
static int byte_for(uint32_t c)
{
    int b = text_byte(c);
    if (b >= 0 && c != 0xad)
        return b;
    if ((c >= 0x2000 && c <= 0x200a) || c == 0x202f || c == 0x205f || c == 0x3000)
        return ' ';
    if (c == 0xad || (c >= 0x200b && c <= 0x200f) || c == 0xfeff || (c >= 0x2060 && c <= 0x2064) || c < 32 ||
        (c >= 0xfe00 && c <= 0xfe0f))
        return 0;
    if (c == 0x2010 || c == 0x2011 || c == 0x2012)
        return '-';
    if (c == 0x2015)
        return (unsigned char)TEXT_EM_DASH[0];
    if (c == 0x201a || c == 0x2032)
        return c == 0x201a ? ',' : '\'';
    if (c == 0x201e || c == 0x2033)
        return '"';
    if (c == 0x2039 || c == 0x203a)
        return c == 0x2039 ? '<' : '>';
    if (c == 0x25cf || c == 0x25aa || c == 0x25a0 || c == 0x2043 || c == 0x2219 || (c >= 0xf000 && c <= 0xf0ff))
        return (unsigned char)TEXT_BULLET[0];
    return (unsigned char)TEXT_MISSING[0];
}

static uint32_t capital(uint32_t c)
{
    if ((c >= 'a' && c <= 'z') || (c >= 0xe0 && c <= 0xfe && c != 0xf7))
        return c - 32;
    return c == 0x153 ? 0x152 : c == 0xff ? 0x178 : c;
}

/* In 1/64 px. */
static int advance(int face, int px, int byte)
{
    return byte ? text_glyph_of(&doc_faces[face], (char)byte)->adv64 * px / MASTER : 0;
}

static int face_ascent(int px) { return (doc_faces[0].ascent * px + MASTER - 1) / MASTER; }
static int face_descent(int px) { return (doc_faces[0].descent * px + MASTER - 1) / MASTER; }

/* A master glyph shrunk to px: each pixel the average of what it covers. */
static struct scaled *shrink(int face, int px, int byte)
{
    const struct text_glyph *g = text_glyph_of(&doc_faces[face], (char)byte);
    const uint8_t *cov = doc_faces[face].cov + g->off;
    /* in px-ths of a master pixel: the glyph starts at xoff * px, a screen pixel is MASTER wide */
    int gx = g->xoff * px, gy = g->yoff * px;
    int x0 = gx >= 0 ? gx / MASTER : -((-gx + MASTER - 1) / MASTER);
    int y0 = gy >= 0 ? gy / MASTER : -((-gy + MASTER - 1) / MASTER);
    int x1 = (gx + g->w * px + MASTER * 64 - 1) / MASTER - 64;
    int y1 = (gy + g->h * px + MASTER * 64 - 1) / MASTER - 64;
    int w = g->w ? x1 - x0 : 0, h = g->h ? y1 - y0 : 0;
    struct scaled *s = calloc(1, sizeof(*s) + (size_t)w * (size_t)h);
    if (!s)
        return 0;
    s->x = (int16_t)x0;
    s->y = (int16_t)y0;
    s->w = (uint16_t)w;
    s->h = (uint16_t)h;
    for (int v = 0; v < h; v++) {
        int top = (y0 + v) * MASTER - gy, bottom = top + MASTER;
        for (int u = 0; u < w; u++) {
            int left = (x0 + u) * MASTER - gx, right = left + MASTER;
            unsigned sum = 0;
            for (int j = top > 0 ? top / px : 0; j < g->h && j * px < bottom; j++) {
                int oh = ((j + 1) * px < bottom ? (j + 1) * px : bottom) - (j * px > top ? j * px : top);
                for (int i = left > 0 ? left / px : 0; i < g->w && i * px < right; i++) {
                    int ow = ((i + 1) * px < right ? (i + 1) * px : right) - (i * px > left ? i * px : left);
                    sum += cov[j * g->w + i] * (unsigned)(ow * oh);
                }
            }
            unsigned a = sum / (MASTER * MASTER);
            a += a * (255 - a) / 700;           /* thin strokes on white look grey: darken a little */
            s->cov[v * w + u] = (uint8_t)(a > 255 ? 255 : a);
        }
    }
    return s;
}

static void draw_char(struct page_layout *p, struct gfx_surface *s, int x, int y, int face, int px, int byte,
                      uint32_t colour)
{
    struct scaled ***row = &p->cache[face][px - PX_MIN];
    if (!*row && !(*row = calloc(256, sizeof(**row))))
        return;
    struct scaled **slot = &(*row)[byte & 255];
    if (!*slot && !(*slot = shrink(face, px, byte)))
        return;
    const struct scaled *g = *slot;
    for (int v = 0; v < g->h; v++) {
        int py = y + g->y + v;
        if (py < 0 || py >= s->h)
            continue;
        uint32_t *line = s->px + py * s->stride;
        for (int u = 0; u < g->w; u++) {
            int qx = x + g->x + u;
            unsigned a = g->cov[v * g->w + u];
            if (a && qx >= 0 && qx < s->w)
                line[qx] = a == 255 ? colour : gfx_mix(colour, line[qx], a);
        }
    }
}

/* --- the list of things to draw ------------------------------------------------------- */

static struct item *add_item(struct page_layout *p, int kind, int x, int y, int w, int h, uint32_t colour)
{
    struct group *g = p->now;
    if (g->n == g->cap) {
        int cap = g->cap ? g->cap * 2 : 8;
        struct item *v = realloc(g->item, (size_t)cap * sizeof(*v));
        if (!v) {
            p->failed = 1;
            return 0;
        }
        g->item = v;
        g->cap = cap;
    }
    struct item *it = &g->item[g->n++];
    memset(it, 0, sizeof(*it));
    it->kind = (uint8_t)kind;
    it->x = x;
    it->y = y;
    it->w = w;
    it->h = h;
    it->colour = colour;
    return it;
}

static void still_busy(struct page_layout *p)
{
    if (p->busy && !(++p->ticks & 63))
        p->busy();
}

/* --- paragraphs ----------------------------------------------------------------------- */

static int twips(int t) { return t * 9 / 100; }          /* indents and spacing across */

static int size_px(int half_points)
{
    int px = half_points * 13 / 10;                     /* 11 pt is 28 px */
    return px < TEXT_PX_MIN ? TEXT_PX_MIN : px > PX_MAX ? PX_MAX : px;
}

/* How a run is drawn: its size, face, and how far its baseline is moved up. */
struct look {
    int px, face, up;
};

static struct look run_look(const struct dx_run *r, int shrink_by)
{
    struct look l;
    l.px = size_px(r->half_points) * shrink_by / 100;
    if (l.px < PX_MIN + 2)
        l.px = PX_MIN + 2;
    l.up = 0;
    if (r->flags & (RUN_SUPER | RUN_SUB)) {
        l.up = r->flags & RUN_SUPER ? l.px * 34 / 100 : -(l.px * 14 / 100);
        l.px = l.px * 66 / 100;
        if (l.px < PX_MIN)
            l.px = PX_MIN;
    }
    l.face = (r->flags & RUN_BOLD ? 1 : 0) | (r->flags & RUN_ITALIC ? 2 : 0);
    return l;
}

/* A place in a paragraph's text. */
struct at {
    int run;
    uint32_t i;
};

static int dark(uint32_t c)
{
    return ((c >> 16 & 255) * 3 + (c >> 8 & 255) * 6 + (c & 255)) / 10 < 110;
}

static int measure_char(const struct docx *d, const struct dx_run *r, uint32_t i, const struct look *l, int pen64,
                        int origin64, int *byte)
{
    uint32_t c = d->text[r->start + i];
    if (c == '\t') {
        *byte = 0;
        int in = pen64 - origin64;
        if (in < 0)
            return -in;
        return (in / (TAB * 64) + 1) * TAB * 64 - in;
    }
    if (r->flags & RUN_CAPS)
        c = capital(c);
    *byte = c == '\n' ? 0 : byte_for(c);
    return advance(l->face, l->px, *byte);
}

/* One line, from `from` up to (not including) `to`, at pen64: the text items and what's under them. */
static void emit_line(struct page_layout *p, const struct dx_block *b, struct at from, struct at to, int pen64,
                      int origin64, int top, int height, int baseline, int shrink_by, uint32_t paper)
{
    const struct docx *d = p->d;
    for (struct at a = from; a.run < b->first_run + b->nruns && (a.run < to.run || (a.run == to.run && a.i < to.i));) {
        const struct dx_run *r = &d->run[a.run];
        uint32_t end = a.run == to.run ? to.i : r->len;
        struct look l = run_look(r, shrink_by);
        while (a.i < end) {
            /* a piece: up to a tab or a break, which only move the pen */
            uint32_t j = a.i;
            int start64 = pen64, byte;
            while (j < end && d->text[r->start + j] != '\t' && d->text[r->start + j] != '\n') {
                pen64 += measure_char(d, r, j, &l, pen64, origin64, &byte);
                j++;
            }
            uint32_t under = r->back != DX_NO_COLOUR ? r->back : paper;
            if (j > a.i) {
                int x = start64 >> 6, w = ((pen64 + 63) >> 6) - x;
                if (r->back != DX_NO_COLOUR)
                    add_item(p, IT_BACK, x, top, w, height, r->back);
                uint32_t ink = r->colour != DX_NO_COLOUR ? r->colour : dark(under) ? 0xffffffu : INK;
                struct item *it = add_item(p, IT_TEXT, start64, baseline - l.up - face_ascent(l.px), w,
                                           face_ascent(l.px) + face_descent(l.px), ink);
                if (it) {
                    it->face = (uint8_t)l.face;
                    it->px = (uint8_t)l.px;
                    it->flags = r->flags;
                    it->start = r->start + a.i;
                    it->len = j - a.i;
                }
            }
            if (j < end) {
                pen64 += measure_char(d, r, j, &l, pen64, origin64, &byte);
                j++;
            }
            a.i = j;
        }
        if (a.run == to.run)
            break;
        a.run++;
        a.i = 0;
    }
}

/* The width of a UTF-8 string in the regular face. */
static int string_width64(const char *s, int px)
{
    int n = (int)strlen(s), w = 0;
    for (int i = 0; i < n;) {
        uint32_t c;
        i += text_utf8_next(s + i, n - i, &c);
        w += advance(0, px, byte_for(c));
    }
    return w;
}

static void add_line(struct page_layout *p, const struct line_at *l)
{
    struct group *g = p->now;
    if (g->nline == g->cap_line) {
        int cap = g->cap_line ? g->cap_line * 2 : 4;
        struct line_at *v = realloc(g->line, (size_t)cap * sizeof(*v));
        if (!v) {
            p->failed = 1;
            return;
        }
        g->line = v;
        g->cap_line = cap;
    }
    g->line[g->nline++] = *l;
}

/* A place in a paragraph as a count of its characters (one that may be changed has them in one piece). */
static int offset_of(const struct docx *d, const struct dx_block *b, struct at at, int total)
{
    return at.run < b->first_run + b->nruns ? (int)(d->run[at.run].start + at.i - d->run[b->first_run].start) : total;
}

/* Returns the y below the paragraph. */
static int lay_paragraph(struct page_layout *p, const struct dx_block *b, int x, int y, int width, int shrink_by,
                         uint32_t paper)
{
    const struct docx *d = p->d;
    int left = twips(b->left), right = twips(b->right), first = twips(b->first);
    if (left > width / 2)
        left = width / 2;
    if (left < 0)
        left = 0;
    if (right > width / 4)
        right = width / 4;
    if (left + first < 0)
        first = -left;
    if (first > width / 3)
        first = width / 3;
    y += b->before * 13 / 100;
    if (b->back != DX_NO_COLOUR)
        paper = b->back;

    int own_px = size_px(b->half_points) * shrink_by / 100;
    if (own_px < PX_MIN + 2)
        own_px = PX_MIN + 2;
    int last_run = b->first_run + b->nruns;
    struct at at = { b->first_run, 0 };
    int line_no = 0, forced = 0, total = 0;
    for (int r = b->first_run; r < last_run; r++)
        total += (int)d->run[r].len;
    do {
        int line_left = x + left + (line_no ? 0 : first), text_left = line_left;
        if (!line_no && b->label[0]) {
            int after_label = line_left + ((string_width64(b->label, own_px) + 63) >> 6) + 12;
            text_left = after_label > x + left ? after_label : x + left;
        }
        int room64 = (x + width - right - text_left) * 64;
        if (room64 < 64 * 40)
            room64 = 64 * 40;
        int origin64 = (x + left) * 64;

        /* how much goes on this line */
        struct at a = at, cut = at;
        int pen = text_left * 64, ink_end = pen, cut_end = pen, have_cut = 0, any = 0, end_here = 0;
        int ascent = 0, descent = 0, cut_ascent = 0, cut_descent = 0;
        forced = 0;
        while (a.run < last_run && !end_here) {
            const struct dx_run *r = &d->run[a.run];
            if (a.i >= r->len) {
                a.run++;
                a.i = 0;
                continue;
            }
            struct look l = run_look(r, shrink_by);
            uint32_t c = d->text[r->start + a.i];
            int byte, w = measure_char(d, r, a.i, &l, pen, origin64, &byte);
            int blank = c == ' ' || c == '\t' || c == '\n';
            if (!blank && any && pen + w > text_left * 64 + room64) {
                if (have_cut) {
                    a = cut;
                    ink_end = cut_end;
                    ascent = cut_ascent;
                    descent = cut_descent;
                }
                break;
            }
            int up = face_ascent(l.px) + (l.up > 0 ? l.up : 0), down = face_descent(l.px) + (l.up < 0 ? -l.up : 0);
            ascent = up > ascent ? up : ascent;
            descent = down > descent ? down : descent;
            pen += w;
            a.i++;
            any = 1;
            if (!blank)
                ink_end = pen;
            if (blank || c == '-') {
                cut = a;
                cut_end = ink_end;
                cut_ascent = ascent;
                cut_descent = descent;
                have_cut = 1;
            }
            if (c == '\n')
                end_here = forced = 1;
            still_busy(p);
        }
        if (!ascent) {
            ascent = face_ascent(own_px);
            descent = face_descent(own_px);
        }
        int plain = ascent + descent, height = plain * b->spacing / 240;
        if (height < plain * 9 / 10)
            height = plain * 9 / 10;
        int baseline = y + (height - plain) / 2 + ascent;

        int shift = 0, spare = room64 - (ink_end - text_left * 64);
        if (spare > 0 && b->align != DX_LEFT)
            shift = b->align == DX_CENTRE ? spare / 2 : spare;
        if (paper == b->back && b->back != DX_NO_COLOUR)
            add_item(p, IT_BACK, x + left, y, width - left - right, height, b->back);
        if (!line_no && b->label[0]) {
            struct item *it = add_item(p, IT_LABEL, line_left * 64 + shift, baseline - face_ascent(own_px),
                                       text_left - line_left, face_ascent(own_px) + face_descent(own_px),
                                       dark(paper) ? 0xffffffu : INK);
            if (it) {
                it->px = (uint8_t)own_px;
                memcpy(it->label, b->label, sizeof(it->label));
            }
        }
        emit_line(p, b, at, a, text_left * 64 + shift, origin64 + shift, y, height, baseline, shrink_by, paper);
        if (b->src >= 0) {
            struct line_at l = { b->uid, offset_of(d, b, at, total), offset_of(d, b, a, total), text_left * 64 + shift,
                                 origin64 + shift, y, height, x, x + width, shrink_by };
            add_line(p, &l);
        }
        y += height;
        at = a;
        line_no++;
        /* past runs that are used up */
        while (at.run < last_run && at.i >= d->run[at.run].len) {
            at.run++;
            at.i = 0;
        }
    } while ((at.run < last_run || forced) && !p->failed);
    return y + b->after * 13 / 100;
}

/* --- pictures ------------------------------------------------------------------------- */

/* The decoder's memory, all of it given back after each picture. */
static void *pieces[256];
static int npieces;
static struct page_layout *decoding;

static void *piece(uint32_t n)
{
    if (npieces >= 256)
        return 0;
    void *m = calloc(1, n ? n : 1);
    if (m)
        pieces[npieces++] = m;
    return m;
}

static void decoding_busy(void)
{
    if (decoding && decoding->busy)
        decoding->busy();
}

/* Picture n, no wider than max_w; NULL if it can't be shown. */
static struct picture *load_picture(struct page_layout *p, int n, int max_w)
{
    struct picture *pic = &p->picture[n];
    if (pic->tried)
        return pic->px ? pic : 0;
    pic->tried = 1;
    size_t len = 0;
    uint8_t *data = zip_read(&p->d->zip, p->d->image[n].part, PICTURE_BYTES, &len);
    struct image im;
    const char *why = 0;
    decoding = p;
    decoding_busy();
    image_busy = decoding_busy;
    if (data && image_recognise(data, (uint32_t)len) && !image_decode(data, (uint32_t)len, piece, &im, &why) &&
        im.w > 0 && im.h > 0) {
        int w = im.w > max_w ? max_w : im.w;
        long h = (long)im.h * w / im.w;
        if (h < 1)
            h = 1;
        if (h > 4000)
            h = 4000;
        if (p->picture_pixels + (unsigned)w * (unsigned)h <= PICTURE_LIMIT &&
            (pic->px = malloc((size_t)w * (size_t)h * 4))) {
            gfx_scale_argb(im.px, im.w, im.h, im.w, pic->px, w, (int)h);
            pic->w = w;
            pic->h = (int)h;
            p->picture_pixels += (unsigned)w * (unsigned)h;
        }
    }
    while (npieces)
        free(pieces[--npieces]);
    decoding = 0;
    free(data);
    return pic->px ? pic : 0;
}

/* --- blocks --------------------------------------------------------------------------- */

static int lay_blocks(struct page_layout *p, const struct dx_blocks *list, int x, int y, int width, int shrink_by,
                      uint32_t paper);

static int lay_note(struct page_layout *p, const char *note, int x, int y, int width)
{
    struct item *it = add_item(p, IT_NOTE, x, y + 8, width, 60, 0);
    if (it)
        it->str = note;
    return y + 76;
}

static int lay_table(struct page_layout *p, const struct dx_table *t, int x, int y, int width, int shrink_by,
                     uint32_t paper)
{
    int ncols = t->ncols;
    for (int r = 0; r < t->nrows; r++) {
        int n = 0;
        for (int c = 0; c < t->row[r].ncells; c++)
            n += t->row[r].cell[c].span;
        if (n > ncols)
            ncols = n;
    }
    if (ncols < 1)
        return y;
    if (ncols > 40)
        ncols = 40;
    /* the columns' places: the document's proportions, across the whole width */
    int edge[41];
    long total = 0, so_far = 0;
    for (int c = 0; c < ncols; c++)
        total += c < t->ncols ? t->col[c] : 1000;
    edge[0] = x;
    for (int c = 0; c < ncols; c++) {
        so_far += c < t->ncols ? t->col[c] : 1000;
        edge[c + 1] = x + (int)(so_far * width / total);
    }
    int smaller = ncols >= 6 ? shrink_by * 72 / 100 : ncols >= 4 ? shrink_by * 85 / 100 : shrink_by;
    y += 10;
    for (int r = 0; r < t->nrows && !p->failed; r++) {
        const struct dx_row *row = &t->row[r];
        int col = 0, bottom = y + 36, left[40], right[40], n = 0;
        for (int c = 0; c < row->ncells && col < ncols; c++) {
            const struct dx_cell *cell = &row->cell[c];
            int to = col + cell->span < ncols ? col + cell->span : ncols;
            left[n] = edge[col];
            right[n] = edge[to];
            int inner = right[n] - left[n] - 2 * CELL_PAD;
            if (!cell->merged_up && inner > 8) {
                int end = lay_blocks(p, &cell->blocks, left[n] + CELL_PAD, y + 4, inner, smaller,
                                     cell->fill != DX_NO_COLOUR ? cell->fill : paper) + 4;
                if (end > bottom)
                    bottom = end;
            }
            col = to;
            n++;
        }
        for (int c = 0; c < n; c++) {
            const struct dx_cell *cell = &row->cell[c];
            if (cell->fill != DX_NO_COLOUR)
                add_item(p, IT_FILL, left[c], y, right[c] - left[c], bottom - y, cell->fill);
            if (!cell->merged_up)
                add_item(p, IT_LINE, left[c], y, right[c] - left[c], 2, LINE_GREY);
            /* neighbours share an edge: each is drawn at its own place, once as seen */
            add_item(p, IT_LINE, left[c], y, 2, bottom - y + 2, LINE_GREY);
            add_item(p, IT_LINE, right[c], y, 2, bottom - y + 2, LINE_GREY);
            if (r == t->nrows - 1)
                add_item(p, IT_LINE, left[c], bottom, right[c] - left[c] + 2, 2, LINE_GREY);
        }
        y = bottom;
    }
    return y + 18;
}

static int lay_block(struct page_layout *p, const struct dx_block *b, int x, int y, int width, int shrink_by,
                     uint32_t paper)
{
    still_busy(p);
    switch (b->kind) {
    case DX_PARA:
        return lay_paragraph(p, b, x, y, width, shrink_by, paper);
    case DX_TABLE:
        return lay_table(p, b->table, x, y, width, shrink_by, paper);
    case DX_NOTE:
        return lay_note(p, b->note, x, y, width);
    case DX_RULE:
        add_item(p, IT_LINE, x, y + 22, width, 2, 0xd0d0d0u);
        return y + 46;
    case DX_IMAGE: {
        /* its size on the page, as a part of a 6.5 inch line */
        long want = b->width_emu ? (long)b->width_emu * (p->width - 2 * SIDE) / 5943600 : 0;
        if (want > width)
            want = width;
        if (b->width_emu && want < 8)
            want = 8;
        struct picture *pic = load_picture(p, b->image, want ? (int)want : width);
        if (!pic)
            return lay_note(p, "A picture isn't shown here.", x, y, width);
        int w = want ? (int)want : pic->w;
        long h = b->width_emu && b->height_emu ? (long)w * b->height_emu / b->width_emu : (long)pic->h * w / pic->w;
        if (h < 1)
            h = 1;
        if (h > 4000)
            h = 4000;
        int ix = x + (b->align == DX_CENTRE ? (width - w) / 2 : b->align == DX_RIGHT ? width - w : 0);
        struct item *it = add_item(p, IT_IMAGE, ix, y + 6, w, (int)h, 0);
        if (it)
            it->start = (uint32_t)b->image;
        return y + (int)h + 18;
    }
    }
    return y;
}

static int lay_blocks(struct page_layout *p, const struct dx_blocks *list, int x, int y, int width, int shrink_by,
                      uint32_t paper)
{
    for (int i = 0; i < list->n && !p->failed; i++)
        y = lay_block(p, &list->v[i], x, y, width, shrink_by, paper);
    return y;
}

static void group_free(struct group *g)
{
    free(g->item);
    free(g->line);
    memset(g, 0, sizeof(*g));
}

void page_free(struct page_layout *p)
{
    if (!p)
        return;
    for (int f = 0; f < 4; f++)
        for (int s = 0; s <= PX_MAX - PX_MIN; s++)
            if (p->cache[f][s]) {
                for (int c = 0; c < 256; c++)
                    free(p->cache[f][s][c]);
                free(p->cache[f][s]);
            }
    for (int i = 0; p->picture && i < p->d->nimage; i++)
        free(p->picture[i].px);
    free(p->picture);
    for (int i = 0; i < p->ngroup; i++)
        group_free(&p->group[i]);
    free(p->group);
    free(p);
}

static uint32_t label_sum(const struct dx_block *b, uint32_t h)
{
    if (b->kind == DX_PARA) {
        for (const char *c = b->label; *c; c++)
            h = (h ^ (uint8_t)*c) * 16777619u;
        h = (h ^ 0xff) * 16777619u;
    } else if (b->kind == DX_TABLE) {
        for (int r = 0; r < b->table->nrows; r++)
            for (int c = 0; c < b->table->row[r].ncells; c++)
                for (int i = 0; i < b->table->row[r].cell[c].blocks.n; i++)
                    h = label_sum(&b->table->row[r].cell[c].blocks.v[i], h);
    }
    return h;
}

/* Lays the body's block i out into group i (empty). */
static void lay_group(struct page_layout *p, int i)
{
    struct group *g = &p->group[i];
    p->now = g;
    g->y1 = lay_block(p, &p->d->body.v[i], SIDE, 0, p->width - 2 * SIDE, 100, PAGE_PAPER);  /* its height, for now */
    g->labels = label_sum(&p->d->body.v[i], 2166136261u);
}

/* Where each group starts, down the page. */
static void place_groups(struct page_layout *p)
{
    int y = 24;
    for (int i = 0; i < p->ngroup; i++) {
        struct group *g = &p->group[i];
        int h = g->y1 - g->y0;
        g->y0 = y;
        g->y1 = y += h;
    }
    p->height = y + 40;
}

static int group_room(struct page_layout *p, int n)
{
    if (n <= p->cap_group)
        return 0;
    int cap = n + n / 4 + 16;
    struct group *v = realloc(p->group, (size_t)cap * sizeof(*v));
    if (!v)
        return -1;
    p->group = v;
    p->cap_group = cap;
    return 0;
}

struct page_layout *page_make(const struct docx *d, int width, void (*busy)(void))
{
    struct page_layout *p = calloc(1, sizeof(*p));
    if (!p)
        return 0;
    p->d = d;
    p->width = width;
    p->busy = busy;
    p->generation = d->generation;
    p->picture = calloc((size_t)d->nimage + 1, sizeof(*p->picture));
    if (!p->picture || group_room(p, d->body.n + 1)) {
        page_free(p);
        return 0;
    }
    memset(p->group, 0, (size_t)p->cap_group * sizeof(*p->group));
    for (int i = 0; i < d->body.n && !p->failed; i++) {
        p->ngroup++;
        lay_group(p, i);
    }
    if (d->cut && !p->failed) {
        p->now = &p->group[p->ngroup++];
        p->now->y1 = lay_note(p, "This document is too long: the rest isn't shown.", SIDE, 0, width - 2 * SIDE);
    }
    if (p->failed) {
        page_free(p);
        return 0;
    }
    place_groups(p);
    return p;
}

int page_update(struct page_layout *p, int first, int old, int now)
{
    const struct docx *d = p->d;
    if (first < 0)
        return 0;
    if (first + old > p->ngroup || first + now > d->body.n || group_room(p, p->ngroup - old + now))
        return -1;
    for (int i = 0; i < old; i++)
        group_free(&p->group[first + i]);
    memmove(p->group + first + now, p->group + first + old, (size_t)(p->ngroup - first - old) * sizeof(*p->group));
    memset(p->group + first, 0, (size_t)now * sizeof(*p->group));
    p->ngroup += now - old;
    /* the document's text was moved: every place that points into it is stale */
    int all = p->generation != d->generation;
    p->generation = d->generation;
    p->failed = 0;
    for (int i = 0; i < p->ngroup && i < d->body.n && !p->failed; i++) {
        int fresh = i >= first && i < first + now;
        if (!fresh && !all && p->group[i].labels == label_sum(&d->body.v[i], 2166136261u))
            continue;
        if (!fresh)
            group_free(&p->group[i]);
        lay_group(p, i);
    }
    place_groups(p);
    return p->failed ? -1 : 0;
}

int page_height(const struct page_layout *p)
{
    return p->height;
}

/* --- places in the text --------------------------------------------------------------- */

/* The line a place is on: its group in *g. NULL if it isn't shown. */
static const struct line_at *line_of(const struct page_layout *p, struct dx_pos at, const struct group **g)
{
    for (int i = 0; i < p->ngroup; i++) {
        const struct group *gr = &p->group[i];
        for (int k = 0; k < gr->nline; k++) {
            if (gr->line[k].uid != at.uid)
                continue;
            while (k + 1 < gr->nline && gr->line[k + 1].uid == at.uid && at.off >= gr->line[k].to)
                k++;
            *g = gr;
            return &gr->line[k];
        }
    }
    return 0;
}

static int last_of_paragraph(const struct group *g, const struct line_at *l)
{
    return l + 1 >= g->line + g->nline || l[1].uid != l->uid;
}

/* The pen, in 1/64 px, before character `off` of line l; or, with off < 0, the
 * character boundary nearest x px (into *near). */
static int walk_line(const struct page_layout *p, const struct group *g, const struct line_at *l, int off, int x,
                     int *near)
{
    const struct docx *d = p->d;
    const struct dx_block *b = dx_find(d, l->uid);
    /* a line that wraps can't have the cursor after its last space or break */
    int end = last_of_paragraph(g, l) || l->to <= l->from ? l->to : l->to - 1;
    int pen = l->x64, k = 0;
    for (int r = b ? b->first_run : 0; b && r < b->first_run + b->nruns; r++) {
        const struct dx_run *run = &d->run[r];
        struct look look = run_look(run, l->shrink_by);
        for (uint32_t i = 0; i < run->len; i++, k++) {
            if (k < l->from)
                continue;
            if (off >= 0 && k >= off)
                return pen;
            if (off < 0 && k >= end)
                goto out;
            int byte, w = measure_char(d, run, i, &look, pen, l->origin64, &byte);
            if (off < 0 && x * 64 < pen + w / 2) {
                *near = k;
                return pen;
            }
            pen += w;
        }
    }
out:
    if (near)
        *near = off < 0 ? end : off;
    return pen;
}

int page_cursor(const struct page_layout *p, int uid, int off, int *x, int *y, int *h)
{
    const struct group *g;
    const struct line_at *l = line_of(p, (struct dx_pos){ uid, off }, &g);
    if (!l)
        return 0;
    *x = (walk_line(p, g, l, off, 0, 0) + 32) >> 6;
    if (*x > l->right)
        *x = l->right;
    *y = g->y0 + l->y;
    *h = l->h;
    return 1;
}

static int off_to_side(const struct line_at *l, int x)
{
    return x < l->left ? l->left - x : x > l->right ? x - l->right : 0;
}

int page_hit(const struct page_layout *p, int x, int y, struct dx_pos *at)
{
    const struct line_at *best = 0;
    const struct group *in = 0;
    long best_far = 0;
    for (int i = 0; i < p->ngroup; i++) {
        const struct group *g = &p->group[i];
        if (g->y1 < y - 40 || g->y0 > y + 40)
            continue;
        for (int k = 0; k < g->nline; k++) {
            const struct line_at *l = &g->line[k];
            int top = g->y0 + l->y;
            int away = y < top ? top - y : y >= top + l->h ? y - top - l->h + 1 : 0;
            if (away > 24)
                continue;
            long far = (long)away * 100000 + off_to_side(l, x);
            if (!best || far < best_far) {
                best = l;
                in = g;
                best_far = far;
            }
        }
    }
    if (!best || off_to_side(best, x) > 40)
        return 0;
    int near = 0;
    walk_line(p, in, best, -1, x, &near);
    *at = (struct dx_pos){ best->uid, near };
    return 1;
}

int page_vertical(const struct page_layout *p, struct dx_pos from, int way, int x, struct dx_pos *to)
{
    const struct group *g;
    const struct line_at *now = line_of(p, from, &g);
    if (!now)
        return 0;
    int top = g->y0 + now->y;
    const struct line_at *best = 0;
    const struct group *in = 0;
    long best_far = 0;
    for (int i = 0; i < p->ngroup; i++)
        for (int k = 0; k < p->group[i].nline; k++) {
            const struct line_at *l = &p->group[i].line[k];
            int gap = (p->group[i].y0 + l->y - top) * (way < 0 ? -1 : 1);
            if (gap <= 2)
                continue;
            long far = (long)gap * 100000 + off_to_side(l, x);
            if (!best || far < best_far) {
                best = l;
                in = &p->group[i];
                best_far = far;
            }
        }
    if (!best)
        return 0;
    int near = 0;
    walk_line(p, in, best, -1, x, &near);
    *to = (struct dx_pos){ best->uid, near };
    return 1;
}

void page_line_ends(const struct page_layout *p, struct dx_pos at, int *start, int *end)
{
    const struct group *g;
    const struct line_at *l = line_of(p, at, &g);
    *start = l ? l->from : at.off;
    *end = !l ? at.off : last_of_paragraph(g, l) || l->to <= l->from ? l->to : l->to - 1;
}

void page_mark(const struct page_layout *p, struct gfx_surface *s, int scroll, int uid, int from, int to,
               uint32_t colour)
{
    for (int i = 0; i < p->ngroup; i++) {
        const struct group *g = &p->group[i];
        if (g->y1 <= scroll || g->y0 >= scroll + s->h)
            continue;
        for (int k = 0; k < g->nline; k++) {
            const struct line_at *l = &g->line[k];
            if (l->uid != uid || l->to <= from || l->from >= to)
                continue;
            int a = from > l->from ? from : l->from, b = to < l->to ? to : l->to;
            int x0 = (walk_line(p, g, l, a, 0, 0) + 32) >> 6, x1 = (walk_line(p, g, l, b, 0, 0) + 32) >> 6;
            if (x1 > l->right)
                x1 = l->right;
            int y0 = g->y0 + l->y - scroll;
            for (int y = y0 < 0 ? 0 : y0; y < y0 + l->h && y < s->h; y++)
                for (int x = x0 < 0 ? 0 : x0; x < x1 && x < s->w; x++)
                    s->px[y * s->stride + x] = gfx_mix(colour, s->px[y * s->stride + x], 70);
        }
    }
}

/* --- drawing -------------------------------------------------------------------------- */

static void draw_item(struct page_layout *p, struct gfx_surface *s, const struct item *it, int y)
{
    switch (it->kind) {
    case IT_FILL:
    case IT_BACK:
    case IT_LINE:
        gfx_fill_rect(s, it->x, y, it->w, it->h, it->colour);
        break;
    case IT_TEXT: {
        int pen = it->x;
        const uint32_t *text = p->d->text + it->start;
        for (uint32_t i = 0; i < it->len; i++) {
            uint32_t c = text[i];
            if (it->flags & RUN_CAPS)
                c = capital(c);
            int byte = byte_for(c);
            if (byte && byte != ' ')
                draw_char(p, s, (pen + 32) >> 6, y, it->face, it->px, byte, it->colour);
            pen += advance(it->face, it->px, byte);
        }
        int x = it->x >> 6, w = ((pen + 63) >> 6) - x, thick = it->px / 15 > 1 ? it->px / 15 : 1;
        if (it->flags & RUN_UNDERLINE)
            gfx_fill_rect(s, x, y + face_ascent(it->px) + 2, w, thick, it->colour);
        if (it->flags & RUN_STRIKE)
            gfx_fill_rect(s, x, y + face_ascent(it->px) - it->px * 28 / 100, w, thick, it->colour);
        break;
    }
    case IT_LABEL: {
        int pen = it->x, n = (int)strlen(it->label);
        for (int i = 0; i < n;) {
            uint32_t c;
            i += text_utf8_next(it->label + i, n - i, &c);
            int byte = byte_for(c);
            if (byte && byte != ' ')
                draw_char(p, s, (pen + 32) >> 6, y, 0, it->px, byte, it->colour);
            pen += advance(0, it->px, byte);
        }
        break;
    }
    case IT_IMAGE: {
        const struct picture *pic = &p->picture[it->start];
        if (!pic->px)
            break;
        if (pic->w == it->w && pic->h == it->h)
            gfx_blit_alpha(s, it->x, y, pic->px, pic->w, pic->h, pic->w);
        else
            gfx_blit_alpha_scaled(s, (struct gfx_rect){ it->x, y, it->w, it->h }, pic->px, pic->w, pic->h, pic->w, 255);
        break;
    }
    case IT_NOTE:
        gfx_fill_round_rect(s, it->x, y, it->w, it->h, 12, 0xe8e8e8u);
        text_draw_fit(s, it->x + 16, y + (it->h - text_height(TEXT_SMALL)) / 2, it->str, it->w - 24, TEXT_SMALL,
                      0x5a5a5au);
        break;
    }
}

void page_draw(struct page_layout *p, struct gfx_surface *s, int scroll)
{
    /* the first block that reaches the top of the view */
    int lo = 0, hi = p->ngroup;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (p->group[mid].y1 <= scroll)
            lo = mid + 1;
        else
            hi = mid;
    }
    for (int i = lo; i < p->ngroup && p->group[i].y0 < scroll + s->h; i++) {
        const struct group *g = &p->group[i];
        for (int pass = IT_FILL; pass <= IT_NOTE; pass++)
            for (int k = 0; k < g->n; k++) {
                const struct item *it = &g->item[k];
                if (it->kind != pass)
                    continue;
                int y = g->y0 + it->y - scroll;
                if (y < s->h + 8 && y + it->h > -8)
                    draw_item(p, s, it, y);
            }
    }
}

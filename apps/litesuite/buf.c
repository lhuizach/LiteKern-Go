/* The text being worked on (buf.h). No calls to the system here, so
 * tests/litesuite/test.c checks it on its own. */
#include "buf.h"

#include <stdlib.h>
#include <string.h>

#define GAP_MORE 4096

/* --- the characters ------------------------------------------------------------------ */

static void gap_to(struct buf *b, size_t pos)
{
    if (pos < b->gap)
        memmove(b->t + pos + b->gap_len, b->t + pos, (b->gap - pos) * sizeof(*b->t));
    else if (pos > b->gap)
        memmove(b->t + b->gap, b->t + b->gap + b->gap_len, (pos - b->gap) * sizeof(*b->t));
    b->gap = pos;
}

static int gap_room(struct buf *b, size_t need)
{
    if (b->gap_len >= need)
        return 0;
    size_t cap = b->len + need + GAP_MORE + b->len / 8;
    uint32_t *t = realloc(b->t, cap * sizeof(*t));
    if (!t)
        return -1;
    size_t tail = b->len - b->gap, gap_len = cap - b->len;
    memmove(t + b->gap + gap_len, t + b->gap + b->gap_len, tail * sizeof(*t));
    b->t = t;
    b->cap = cap;
    b->gap_len = gap_len;
    return 0;
}

const uint32_t *buf_text(struct buf *b)
{
    gap_to(b, b->len);
    return b->t;
}

static void copy_out(const struct buf *b, size_t pos, size_t n, uint32_t *to)
{
    for (size_t i = 0; i < n; i++)
        to[i] = buf_at(b, pos + i);
}

/* --- the screen lines ---------------------------------------------------------------- */

struct starts {
    uint32_t *v;
    size_t n, cap;
};

static int starts_add(struct starts *s, size_t at)
{
    if (s->n == s->cap) {
        size_t cap = s->cap ? s->cap * 2 : 64;
        uint32_t *v = realloc(s->v, cap * sizeof(*v));
        if (!v)
            return -1;
        s->v = v;
        s->cap = cap;
    }
    s->v[s->n++] = (uint32_t)at;
    return 0;
}

static int width_of(const struct buf *b, uint32_t c)
{
    if (c == '\n' || c == '\r')
        return 0;
    return c == '\t' ? 4 * b->advance(' ') : b->advance(c);
}

/* The line starts of [from, to): whole paragraphs. */
static int wrap(const struct buf *b, size_t from, size_t to, struct starts *s)
{
    int max = b->width * 64, w = 0;
    size_t start = from, space = 0;             /* space: after the line's last one, or 0 */
    if (starts_add(s, from))
        return -1;
    for (size_t i = from; i < to; i++) {
        uint32_t c = buf_at(b, i);
        if (c == '\n') {
            if (i + 1 < to && starts_add(s, i + 1))
                return -1;
            start = i + 1;
            space = 0;
            w = 0;
            continue;
        }
        int a = width_of(b, c);
        if (w + a > max && i > start && c != ' ') {     /* spaces hang past the edge */
            start = space > start ? space : i;
            space = 0;
            w = 0;
            if (starts_add(s, start))
                return -1;
            for (size_t k = start; k < i; k++) {
                w += width_of(b, buf_at(b, k));
                if (buf_at(b, k) == ' ')
                    space = k + 1;
            }
            if (w + a > max && i > start) {             /* the word alone is still too wide */
                start = i;
                space = 0;
                w = 0;
                if (starts_add(s, start))
                    return -1;
            }
        }
        w += a;
        if (c == ' ')
            space = i + 1;
    }
    /* a newline at the very end leaves an empty line to write on */
    if (to == b->len && to > from && buf_at(b, to - 1) == '\n' && starts_add(s, to))
        return -1;
    return 0;
}

static int lines_room(struct buf *b, size_t n)
{
    if (n <= b->cap_lines)
        return 0;
    size_t cap = n + n / 4 + 64;
    uint32_t *line = realloc(b->line, cap * sizeof(*line));
    if (!line)
        return -1;
    b->line = line;
    b->cap_lines = cap;
    return 0;
}

int buf_rewrap(struct buf *b, int width)
{
    struct starts s = { 0 };
    b->width = width;
    if (wrap(b, 0, b->len, &s) || lines_room(b, s.n)) {
        free(s.v);
        return -1;
    }
    memcpy(b->line, s.v, s.n * sizeof(*s.v));
    b->nlines = s.n;
    free(s.v);
    return 0;
}

size_t buf_line_of(const struct buf *b, size_t pos)
{
    size_t lo = 0, hi = b->nlines;              /* the last start at or before pos */
    while (hi - lo > 1) {
        size_t mid = lo + (hi - lo) / 2;
        if (b->line[mid] <= pos)
            lo = mid;
        else
            hi = mid;
    }
    return lo;
}

/* After ndel characters at pos became nins: wrap the paragraphs touched, keep the rest. */
static int relayout(struct buf *b, size_t pos, size_t ndel, size_t nins)
{
    size_t from = pos, to = pos + nins;
    while (from > 0 && buf_at(b, from - 1) != '\n')
        from--;
    while (to < b->len && buf_at(b, to) != '\n')
        to++;
    if (to < b->len)
        to++;

    size_t first = buf_line_of(b, from);        /* the old lines before `from` didn't move */
    size_t tail = b->nlines;
    if (to < b->len) {
        size_t old_to = to + ndel - nins;
        tail = buf_line_of(b, old_to);
        while (tail > 0 && b->line[tail - 1] >= old_to)
            tail--;
    }
    struct starts s = { 0 };
    size_t ntail = b->nlines - tail;
    if (wrap(b, from, to, &s) || lines_room(b, first + s.n + ntail)) {
        free(s.v);
        return -1;
    }
    memmove(b->line + first + s.n, b->line + tail, ntail * sizeof(*b->line));
    memcpy(b->line + first, s.v, s.n * sizeof(*s.v));
    for (size_t i = first + s.n; i < first + s.n + ntail; i++)
        b->line[i] = (uint32_t)(b->line[i] + nins - ndel);
    b->nlines = first + s.n + ntail;
    free(s.v);
    return 0;
}

/* --- changes ------------------------------------------------------------------------- */

static int splice(struct buf *b, size_t pos, size_t ndel, const uint32_t *ins, size_t nins)
{
    if (gap_room(b, nins))
        return -1;
    gap_to(b, pos);
    b->gap_len += ndel;
    b->len -= ndel;
    memcpy(b->t + b->gap, ins, nins * sizeof(*ins));
    b->gap += nins;
    b->gap_len -= nins;
    b->len += nins;
    /* If there's no memory to wrap the paragraph, wrapping it all would fail too:
     * the old lines are cut back to the text so nothing reads past it. */
    if (relayout(b, pos, ndel, nins)) {
        while (b->nlines > 1 && b->line[b->nlines - 1] > b->len)
            b->nlines--;
    }
    return 0;
}

static void change_free(struct buf_change *c)
{
    free(c->del);
    free(c->ins);
    memset(c, 0, sizeof(*c));
}

static uint32_t *dup(const uint32_t *v, size_t n)
{
    uint32_t *d = malloc((n ? n : 1) * sizeof(*d));
    if (d && n)
        memcpy(d, v, n * sizeof(*d));
    return d;
}

static int grow(uint32_t **v, size_t n, const uint32_t *more, size_t nmore, int in_front)
{
    uint32_t *d = realloc(*v, (n + nmore) * sizeof(*d));
    if (!d)
        return -1;
    if (in_front) {
        memmove(d + nmore, d, n * sizeof(*d));
        memcpy(d, more, nmore * sizeof(*d));
    } else {
        memcpy(d + n, more, nmore * sizeof(*d));
    }
    *v = d;
    return 0;
}

/* Typing a word, or rubbing it out, is one step to undo. */
static int join(struct buf *b, size_t pos, const uint32_t *del, size_t ndel, const uint32_t *ins, size_t nins)
{
    if (!b->nundo || b->nredo)
        return 0;
    struct buf_change *c = &b->undo[b->nundo - 1];
    if (c->after != b->state || c->after == b->saved)    /* undo must be able to reach what was saved */
        return 0;
    if (!ndel && nins == 1 && !c->ndel && pos == c->pos + c->nins && ins[0] != '\n') {
        uint32_t last = c->ins[c->nins - 1];
        if (last == '\n' || (last == ' ' && ins[0] != ' '))
            return 0;
        if (grow(&c->ins, c->nins, ins, 1, 0))
            return 0;
        c->nins++;
    } else if (ndel == 1 && !nins && !c->nins && pos + 1 == c->pos && del[0] != '\n') {
        if (grow(&c->del, c->ndel, del, 1, 1))
            return 0;
        c->ndel++;
        c->pos = pos;
    } else {
        return 0;
    }
    c->after = b->state = ++b->states;
    return 1;
}

int buf_replace(struct buf *b, size_t pos, size_t ndel, const uint32_t *ins, size_t nins)
{
    if (pos > b->len || ndel > b->len - pos || (!ndel && !nins))
        return 0;
    struct buf_change c = { .pos = pos, .ndel = ndel, .nins = nins, .before = b->state };
    c.del = malloc((ndel ? ndel : 1) * sizeof(*c.del));
    c.ins = dup(ins, nins);
    if (!c.del || !c.ins)
        goto fail;
    copy_out(b, pos, ndel, c.del);
    if (splice(b, pos, ndel, c.ins, nins))
        goto fail;
    if (join(b, pos, c.del, ndel, c.ins, nins)) {
        change_free(&c);
        return 0;
    }
    while (b->nredo)
        change_free(&b->redo[--b->nredo]);
    if (b->nundo == BUF_UNDO_MAX) {
        change_free(&b->undo[0]);
        memmove(b->undo, b->undo + 1, (BUF_UNDO_MAX - 1) * sizeof(b->undo[0]));
        b->nundo--;
    }
    c.after = b->state = ++b->states;
    b->undo[b->nundo++] = c;
    return 0;
fail:
    change_free(&c);
    return -1;
}

long buf_undo(struct buf *b)
{
    if (!b->nundo)
        return -1;
    struct buf_change c = b->undo[b->nundo - 1];
    if (splice(b, c.pos, c.nins, c.del, c.ndel))
        return -1;
    b->nundo--;
    b->redo[b->nredo++] = c;
    b->state = c.before;
    return (long)(c.pos + c.ndel);
}

long buf_redo(struct buf *b)
{
    if (!b->nredo)
        return -1;
    struct buf_change c = b->redo[b->nredo - 1];
    if (splice(b, c.pos, c.ndel, c.ins, c.nins))
        return -1;
    b->nredo--;
    b->undo[b->nundo++] = c;
    b->state = c.after;
    return (long)(c.pos + c.nins);
}

int buf_init(struct buf *b, const uint32_t *text, size_t n, int width, int (*advance)(uint32_t))
{
    memset(b, 0, sizeof(*b));
    b->advance = advance;
    b->cap = n + GAP_MORE;
    b->t = malloc(b->cap * sizeof(*b->t));
    if (!b->t)
        return -1;
    if (n)
        memcpy(b->t, text, n * sizeof(*b->t));
    b->len = b->gap = n;
    b->gap_len = GAP_MORE;
    if (buf_rewrap(b, width)) {
        buf_free(b);
        return -1;
    }
    return 0;
}

void buf_free(struct buf *b)
{
    while (b->nundo)
        change_free(&b->undo[--b->nundo]);
    while (b->nredo)
        change_free(&b->redo[--b->nredo]);
    free(b->t);
    free(b->line);
    memset(b, 0, sizeof(*b));
}

/* --- where things are ---------------------------------------------------------------- */

size_t buf_line_last(const struct buf *b, size_t line)
{
    if (line + 1 >= b->nlines)
        return b->len;
    size_t end = b->line[line + 1] - 1;         /* before its newline, or its last character */
    if (end > b->line[line] && buf_at(b, end) == '\n' && buf_at(b, end - 1) == '\r')
        end--;
    return end;
}

int buf_x_of(const struct buf *b, size_t pos)
{
    int w = 0;
    for (size_t i = b->line[buf_line_of(b, pos)]; i < pos; i++)
        w += width_of(b, buf_at(b, i));
    return (w + 32) >> 6;
}

size_t buf_pos_at(const struct buf *b, size_t line, int x)
{
    if (line >= b->nlines)
        line = b->nlines - 1;
    size_t i = b->line[line], last = buf_line_last(b, line);
    for (int w = 0; i < last; i++) {
        int a = width_of(b, buf_at(b, i));
        if (x * 64 < w + a / 2)
            break;
        w += a;
    }
    return i;
}

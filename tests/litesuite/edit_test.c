/* Changing Word documents (apps/litesuite/dxedit.c), checked on the PC; test.sh
 * builds it with the sanitisers.
 *
 *   edit_test DIR OUT   DIR: make-docx.py's samples; saved documents go in OUT,
 *                       for check-docx.py */
#include "docx.h"
#include "dxedit.h"
#include "page.h"
#include "zip.h"
#include "kernel/text.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WIDTH 720

static int checks, failures;
static const char *dir, *out_dir;

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL: %s\n", what);
    }
}

static uint8_t *load(const char *name, size_t *len)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE *f = fopen(path, "rb");
    if (!f) {
        perror(path);
        exit(2);
    }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)n + 1);
    if (!b || fread(b, 1, (size_t)n, f) != (size_t)n)
        exit(2);
    fclose(f);
    *len = (size_t)n;
    return b;
}

static void keep(const char *name, const uint8_t *b, size_t n)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", out_dir, name);
    FILE *f = fopen(path, "wb");
    if (!f || fwrite(b, 1, n, f) != n)
        exit(2);
    fclose(f);
}

static struct docx *open_copy(const uint8_t *b, size_t n)
{
    uint8_t *c = malloc(n + 1);
    memcpy(c, b, n);
    const char *why = 0;
    return docx_open(c, n, &why);
}

/* --- finding things ------------------------------------------------------------------- */

static void para_text(const struct docx *d, const struct dx_block *b, char *out, size_t room)
{
    size_t n = 0;
    for (int r = b->first_run; r < b->first_run + b->nruns; r++)
        for (uint32_t k = 0; k < d->run[r].len && n + 8 < room; k++)
            n += (size_t)text_utf8_put(d->text[d->run[r].start + k], out + n);
    out[n] = 0;
}

struct list_of {
    int uid[20000];
    int n;
};

static void all_paragraphs(const struct docx *d, const struct dx_blocks *list, struct list_of *to)
{
    for (int i = 0; i < list->n; i++) {
        const struct dx_block *b = &list->v[i];
        if (b->kind == DX_PARA && to->n < 20000)
            to->uid[to->n++] = b->uid;
        else if (b->kind == DX_TABLE)
            for (int r = 0; r < b->table->nrows; r++)
                for (int c = 0; c < b->table->row[r].ncells; c++)
                    all_paragraphs(d, &b->table->row[r].cell[c].blocks, to);
    }
}

/* The paragraph holding `part`; 0 if none. */
static int find(const struct docx *d, const char *part)
{
    static struct list_of l;
    l.n = 0;
    all_paragraphs(d, &d->body, &l);
    for (int i = 0; i < l.n; i++) {
        char t[8192];
        para_text(d, dx_find(d, l.uid[i]), t, sizeof(t));
        if (strstr(t, part))
            return l.uid[i];
    }
    return 0;
}

static int text_is(const struct docx *d, int uid, const char *want)
{
    char t[8192];
    const struct dx_block *b = dx_find(d, uid);
    if (!b)
        return 0;
    para_text(d, b, t, sizeof(t));
    if (strcmp(t, want))
        printf("      got \"%s\", wanted \"%s\"\n", t, want);
    return !strcmp(t, want);
}

static int decode(const char *utf8, uint32_t *to, int room)
{
    int n = 0, len = (int)strlen(utf8);
    for (int i = 0; i < len && n < room;) {
        uint32_t c;
        i += text_utf8_next(utf8 + i, len - i, &c);
        to[n++] = c;
    }
    return n;
}

static int type(struct dx_edit *e, struct dx_pos *at, const char *utf8, struct dx_change *ch)
{
    uint32_t c[512];
    int n = decode(utf8, c, 512), err = 0;
    for (int i = 0; i < n && !err; i++)         /* a key at a time, as typed */
        err = dx_replace(e, at->uid, at->off, at->off, &c[i], 1, at, ch);
    return err;
}

/* --- comparing saved files ------------------------------------------------------------ */

/* How many of a's parts aren't byte for byte in b; `but` may differ. */
static int parts_changed(const uint8_t *a, size_t an, const uint8_t *b, size_t bn, const char *but)
{
    struct zip za, zb;
    if (zip_open(&za, a, an) || zip_open(&zb, b, bn))
        return -1;
    static const char *const names[] = {
        "[Content_Types].xml", "_rels/.rels", "word/document.xml", "word/styles.xml", "word/numbering.xml",
        "word/_rels/document.xml.rels", "word/footnotes.xml", "word/media/image1.png",
    };
    int changed = 0;
    for (unsigned i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        size_t x = 0, y = 0;
        uint8_t *p = zip_read(&za, names[i], 1u << 26, &x), *q = zip_read(&zb, names[i], 1u << 26, &y);
        if ((!but || strcmp(but, names[i])) && (!!p != !!q || (p && (x != y || memcmp(p, q, x))))) {
            changed++;
            printf("      changed: %s\n", names[i]);
        }
        free(p);
        free(q);
    }
    return changed;
}

static char *part_of(const uint8_t *b, size_t n, const char *name)
{
    struct zip z;
    size_t len;
    if (zip_open(&z, b, n))
        return 0;
    return (char *)zip_read(&z, name, 1u << 26, &len);
}

static uint32_t *picture(struct page_layout *p, int *h)
{
    *h = page_height(p) < 5000 ? page_height(p) : 5000;
    uint32_t *px = malloc((size_t)WIDTH * (size_t)*h * 4);
    struct gfx_surface s = { px, WIDTH, *h, WIDTH };
    gfx_fill_rect(&s, 0, 0, WIDTH, *h, PAGE_PAPER);
    page_draw(p, &s, 0);
    return px;
}

/* The layout kept up to date looks just like one made now. */
static int same_as_fresh(const struct docx *d, struct page_layout *p)
{
    struct page_layout *fresh = page_make(d, WIDTH, 0);
    if (!fresh || page_height(fresh) != page_height(p)) {
        page_free(fresh);
        return 0;
    }
    int h, h2;
    uint32_t *a = picture(p, &h), *b = picture(fresh, &h2);
    int same = h == h2 && !memcmp(a, b, (size_t)WIDTH * (size_t)h * 4);
    free(a);
    free(b);
    page_free(fresh);
    return same;
}

/* --- the checks ----------------------------------------------------------------------- */

static void test_untouched(const uint8_t *orig, size_t n)
{
    struct docx *d = open_copy(orig, n);
    struct dx_edit *e = dx_edit_new(d);
    size_t len = 0;
    uint8_t *out = dx_save(e, &len);
    check(out != 0, "saving with no changes works");
    check(out && parts_changed(orig, n, out, len, 0) == 0, "no changes: every part is the same");
    check(!dx_dirty(e), "nothing to save");
    free(out);
    dx_edit_free(e);
    docx_close(d);
}

static void test_one_edit(const uint8_t *orig, size_t n)
{
    struct docx *d = open_copy(orig, n);
    struct dx_edit *e = dx_edit_new(d);
    struct dx_change ch;
    int uid = find(d, "La Vienne");
    struct dx_pos at = { uid, dx_length(d, uid) };
    check(uid && dx_can_edit(e, uid), "a list item may be changed");
    check(!type(e, &at, ", près de Châtellerault — œuf & <tag>", &ch), "typing French");
    check(text_is(d, uid, "La Vienne, près de Châtellerault — œuf & <tag>"), "the text is there");
    size_t len = 0;
    uint8_t *out = dx_save(e, &len);
    check(out != 0, "it saves");
    if (out) {
        check(parts_changed(orig, n, out, len, "word/document.xml") == 0, "only document.xml changed");
        char *a = part_of(orig, n, "word/document.xml"), *b = part_of(out, len, "word/document.xml");
        size_t la = strlen(a), lb = strlen(b), front = 0, back = 0;
        while (front < la && front < lb && a[front] == b[front])
            front++;
        while (back < la - front && back < lb - front && a[la - 1 - back] == b[lb - 1 - back])
            back++;
        check(la - front - back < 600 && lb - front - back < 700, "and in it, only that paragraph");
        free(a);
        free(b);
        struct docx *again = open_copy(out, len);
        check(again && find(again, "La Vienne, près de Châtellerault — œuf & <tag>"), "it reads back");
        docx_close(again);
        keep("one-edit.docx", out, len);
        free(out);
    }
    int steps = 0;
    while (!dx_undo(e, &at, &ch))
        steps++;
    check(steps > 1 && steps < 12, "a word at a time is one undo step");
    check(!dx_dirty(e) && text_is(d, uid, "La Vienne"), "undo goes back");
    out = dx_save(e, &len);
    check(out && parts_changed(orig, n, out, len, 0) == 0, "undone: the file as it was, byte for byte");
    free(out);
    while (!dx_redo(e, &at, &ch))
        ;
    check(text_is(d, uid, "La Vienne, près de Châtellerault — œuf & <tag>"), "redo");
    dx_edit_free(e);
    docx_close(d);
}

static void test_shapes(const uint8_t *orig, size_t n)
{
    struct docx *d = open_copy(orig, n);
    struct dx_edit *e = dx_edit_new(d);
    struct page_layout *p = page_make(d, WIDTH, 0);
    struct dx_change ch;
    struct dx_pos at;

    /* split in two, and join again */
    int uid = find(d, "La France compte") ? find(d, "La France compte") : 0;
    check(!uid || !dx_can_edit(e, uid), "a paragraph with a footnote stays as it is");
    uid = find(d, "Words can be");
    check(uid && !dx_can_edit(e, uid), "one with tracked changes and hidden text too");
    uid = find(d, "Avant le cadre");
    check(uid && !dx_can_edit(e, uid), "and one with a box");

    uid = find(d, "Les affluents");
    int blocks = d->body.n;
    check(!dx_enter(e, uid, 4, 4, &at, &ch) && !page_update(p, ch.first, ch.old, ch.now), "Enter in a heading");
    check(d->body.n == blocks + 1 && text_is(d, uid, "Les ") && text_is(d, at.uid, "affluents"), "two paragraphs");
    check(dx_find(d, at.uid)->style == 2, "split in the middle, both are headings");
    check(same_as_fresh(d, p), "the screen after a split");
    check(!dx_join(e, at.uid, &at, &ch) && !page_update(p, ch.first, ch.old, ch.now), "Backspace joins them");
    check(d->body.n == blocks && at.uid == uid && at.off == 4 && text_is(d, uid, "Les affluents"), "one again");
    check(same_as_fresh(d, p), "the screen after a join");

    /* Enter at a heading's end gives ordinary text */
    check(!dx_enter(e, uid, 13, 13, &at, &ch) && !page_update(p, ch.first, ch.old, ch.now), "Enter after a heading");
    check(dx_find(d, at.uid)->style == 0, "what follows is ordinary text");
    check(!type(e, &at, "Nouveau", &ch), "typing on it");
    page_free(p);
    p = page_make(d, WIDTH, 0);

    /* bold, italic, underline */
    int w = at.uid;
    check(!dx_toggle(e, w, 3, 3, RUN_BOLD, &at, &ch) && ch.first >= 0, "Bold inside a word takes the word");
    check(dx_flags(e, w, 0, 7) & RUN_BOLD, "all of it");
    check(!dx_toggle(e, w, 0, 3, RUN_BOLD, &at, &ch) && !(dx_flags(e, w, 0, 3) & RUN_BOLD) &&
          (dx_flags(e, w, 3, 7) & RUN_BOLD), "off for a selection");
    check(!dx_toggle(e, w, 7, 7, RUN_ITALIC, &at, &ch) && ch.first < 0, "Italic at the end waits for typing");
    check(dx_flags(e, w, 7, 7) & RUN_ITALIC, "and shows as on");
    at = (struct dx_pos){ w, 7 };
    check(!type(e, &at, " x", &ch) && (dx_flags(e, w, 7, 9) & RUN_ITALIC) && !(dx_flags(e, w, 3, 7) & RUN_ITALIC),
          "what's typed is italic");
    check(!dx_toggle(e, w, 0, 9, RUN_UNDERLINE, &at, &ch) && (dx_flags(e, w, 0, 9) & RUN_UNDERLINE), "underline");

    /* a heading's bold can be turned off, though the style says bold */
    int title = find(d, "Les fleuves de France");
    check(dx_can_edit(e, title) && (dx_flags(e, title, 0, 3) & RUN_BOLD), "the title is bold by its style");
    check(!dx_toggle(e, title, 0, 3, RUN_BOLD, &at, &ch) && !(dx_flags(e, title, 0, 3) & RUN_BOLD),
          "and can be made not");

    /* headings and lists */
    at = (struct dx_pos){ w, 2 };
    check(!dx_heading(e, w, 1, &at, &ch) && dx_find(d, w)->style == 1 && at.off == 2, "make it a heading");
    check(!dx_heading(e, w, 0, &at, &ch) && dx_find(d, w)->style == 0, "and ordinary again");
    check(!dx_list(e, w, 1, &at, &ch) && dx_list_of(d, w) == 1, "bullets");
    check(!dx_list(e, w, 2, &at, &ch) && dx_list_of(d, w) == 2, "numbers");
    check(!strcmp(dx_find(d, w)->label, "1."), "a new numbered list starts at 1");
    check(!dx_enter(e, w, dx_length(d, w), dx_length(d, w), &at, &ch) && dx_list_of(d, at.uid) == 2 &&
          !strcmp(dx_find(d, at.uid)->label, "2."), "Enter carries the list on");
    int empty = at.uid, before = d->body.n;
    check(!dx_enter(e, empty, 0, 0, &at, &ch) && at.uid == empty && !dx_list_of(d, empty) && d->body.n == before,
          "Enter on an empty item leaves the list");

    /* numbers further down follow a new item */
    int first = find(d, "Lire la leçon"), last = find(d, "Relire");
    check(!strcmp(dx_find(d, last)->label, "3."), "the last step is 3");
    page_free(p);                               /* those weren't laid out as they went */
    p = page_make(d, WIDTH, 0);
    check(!dx_enter(e, first, 13, 13, &at, &ch) && !page_update(p, ch.first, ch.old, ch.now), "a new step");
    check(!strcmp(dx_find(d, last)->label, "4."), "the last becomes 4");
    check(same_as_fresh(d, p), "the numbers on the screen moved too");

    /* a table cell */
    int cell = find(d, "Garonne");
    at = (struct dx_pos){ cell, 7 };
    check(!type(e, &at, " (fleuve)", &ch) && !page_update(p, ch.first, ch.old, ch.now), "typing in a table");
    check(!dx_enter(e, cell, 7, 7, &at, &ch) && !page_update(p, ch.first, ch.old, ch.now), "a new line in a cell");
    check(same_as_fresh(d, p), "the table on the screen");
    check(dx_join(e, find(d, "1006"), &at, &ch) == DX_NO, "nothing joins across cells");

    /* the cursor and taps */
    int x, y, h;
    struct dx_pos hit = { 0, 0 };
    check(page_cursor(p, first, 5, &x, &y, &h) && h > 10, "the cursor has a place");
    check(page_hit(p, x, y + h / 2, &hit) && hit.uid == first && hit.off == 5, "a tap there gives it back");
    struct dx_pos down;
    check(page_vertical(p, hit, 1, x, &down) && page_vertical(p, down, -1, x, &down) && down.uid == first,
          "down and up again");

    size_t len = 0;
    uint8_t *out = dx_save(e, &len);
    check(out != 0, "all that saves");
    if (out) {
        keep("shapes.docx", out, len);
        struct docx *again = open_copy(out, len);
        check(again && find(again, "(fleuve)") && find(again, "Nouveau"), "and reads back");
        docx_close(again);
        free(out);
    }
    while (!dx_undo(e, &at, &ch))
        page_update(p, ch.first, ch.old, ch.now);
    check(!dx_dirty(e) && same_as_fresh(d, p), "undoing everything: the screen");
    out = dx_save(e, &len);
    char *a = out ? part_of(out, len, "word/document.xml") : 0, *b = part_of(orig, n, "word/document.xml");
    check(a && b && !strcmp(a, b), "undoing everything: the text of the file as it was");
    free(a);
    free(b);
    free(out);
    page_free(p);
    dx_edit_free(e);
    docx_close(d);
}

/* A new document, and one with nothing but its text (no styles, no lists). */
static void test_from_nothing(const uint8_t *blank, size_t n, const char *name)
{
    struct docx *d = open_copy(blank, n);
    check(d != 0, "it opens");
    if (!d)
        return;
    struct dx_edit *e = dx_edit_new(d);
    struct dx_change ch;
    struct dx_pos at = { dx_first_editable(e, 0), 0 };
    check(at.uid != 0, "there's a paragraph to write in");
    at.off = dx_length(d, at.uid);
    check(!type(e, &at, "Mon devoir", &ch), "typing a title");
    check(!dx_heading(e, at.uid, 1, &at, &ch) && dx_find(d, at.uid)->style == 1, "a heading, in a bare file");
    check(!dx_enter(e, at.uid, at.off, at.off, &at, &ch) && !type(e, &at, "un", &ch), "a line");
    check(!dx_list(e, at.uid, 1, &at, &ch) && dx_list_of(d, at.uid) == 1, "bullets, in a bare file");
    check(!dx_enter(e, at.uid, 2, 2, &at, &ch) && !type(e, &at, "deux", &ch), "another");
    check(!dx_enter(e, at.uid, 4, 4, &at, &ch) && !dx_list(e, at.uid, 2, &at, &ch), "numbers");
    check(!type(e, &at, "trois", &ch), "text");
    check(dx_list_of(d, at.uid) == 2 && !strcmp(dx_find(d, at.uid)->label, "1."), "numbered 1");
    size_t len = 0;
    uint8_t *out = dx_save(e, &len);
    check(out != 0, "it saves");
    if (out) {
        keep(name, out, len);
        struct docx *again = open_copy(out, len);
        int h = again ? find(again, "Mon devoir") : 0, b = again ? find(again, "deux") : 0;
        check(h && dx_find(again, h)->style == 1, "the heading reads back");
        check(b && dx_list_of(again, b) == 1, "and the bullets");
        docx_close(again);
        free(out);
    }
    dx_edit_free(e);
    docx_close(d);
}

static uint32_t seed = 1234;

static unsigned rnd(unsigned n)
{
    seed = seed * 1103515245u + 12345u;
    return (seed >> 16) % n;
}

/* One thing done at random to some paragraph. */
static void poke(struct dx_edit *e, struct docx *d, struct page_layout *p)
{
    static struct list_of l;
    l.n = 0;
    all_paragraphs(d, &d->body, &l);
    if (!l.n)
        return;
    int uid = l.uid[rnd((unsigned)l.n)], len = dx_length(d, uid);
    int a = (int)rnd((unsigned)len + 1), b = a + (int)rnd((unsigned)(len - a) + 1);
    struct dx_pos at = { uid, a };
    struct dx_change ch = { -1, 0, 0 };
    static const char *const bits[] = { "a", " ", "é", "œ", "€", "<", "&", "\"", "\n", "\t", "mot ", "\xf0\x9f\x98\x80" };
    uint32_t c[8];
    int err;
    switch (rnd(12)) {
    case 0: {
        int k = decode(bits[rnd(12)], c, 8);
        err = dx_replace(e, uid, a, rnd(3) ? a : b, c, k, &at, &ch);
        break;
    }
    case 1: err = dx_replace(e, uid, a, b, 0, 0, &at, &ch); break;
    case 2: err = dx_enter(e, uid, a, rnd(4) ? a : b, &at, &ch); break;
    case 3: err = dx_join(e, uid, &at, &ch); break;
    case 4: err = dx_join_next(e, uid, &at, &ch); break;
    case 5: err = dx_toggle(e, uid, a, b, 1 << rnd(3), &at, &ch); break;
    case 6: err = dx_heading(e, uid, (int)rnd(3), &at, &ch); break;
    case 7: err = dx_list(e, uid, (int)rnd(3), &at, &ch); break;
    case 8: err = dx_undo(e, &at, &ch); break;
    case 9: err = dx_redo(e, &at, &ch); break;
    default: {
        int k = decode(bits[rnd(8)], c, 8);
        err = dx_replace(e, uid, a, a, c, k, &at, &ch);
        break;
    }
    }
    if (!err && p)
        check(!page_update(p, ch.first, ch.old, ch.now), "the layout follows");
}

static void test_random(const uint8_t *orig, size_t n)
{
    int saved = 0, rounds = 25;
    char *was = part_of(orig, n, "word/document.xml");
    for (int round = 0; round < rounds; round++) {
        struct docx *d = open_copy(orig, n);
        struct dx_edit *e = dx_edit_new(d);
        struct page_layout *p = page_make(d, WIDTH, 0);
        for (int i = 0; i < 150; i++) {
            poke(e, d, p);
            if (i % 30 == 29)
                check(same_as_fresh(d, p), "random changes: the screen");
        }
        size_t len = 0;
        uint8_t *out = dx_save(e, &len);
        check(out != 0, "random changes save and read back");
        if (out) {
            saved++;
            char name[64];
            snprintf(name, sizeof(name), "random-%02d.docx", round);
            keep(name, out, len);
            free(out);
        }
        struct dx_pos at;
        struct dx_change ch;
        while (!dx_undo(e, &at, &ch))
            check(!page_update(p, ch.first, ch.old, ch.now), "undo lays out");
        out = dx_save(e, &len);
        char *now = out ? part_of(out, len, "word/document.xml") : 0;
        check(now && !strcmp(now, was), "random changes undone: as it was");
        free(now);
        free(out);
        page_free(p);
        dx_edit_free(e);
        docx_close(d);
    }
    free(was);
    printf("random editing: %d rounds of 150, %d saved\n", rounds, saved);
}

/* Typing for a long time in a long document: memory is given back. */
static void test_long(void)
{
    size_t n;
    uint8_t *b = load("long.docx", &n);
    struct docx *d = open_copy(b, n);
    struct dx_edit *e = dx_edit_new(d);
    struct page_layout *p = page_make(d, WIDTH, 0);
    size_t was = d->ntext;
    int one = find(d, "Paragraph 10:"), two = find(d, "Paragraph 2000:");
    struct dx_change ch;
    uint32_t c = 'x';
    for (int i = 0; i < 1500; i++) {
        struct dx_pos at;
        int uid = i & 1 ? one : two;
        if (dx_replace(e, uid, 0, 0, &c, 1, &at, &ch) || page_update(p, ch.first, ch.old, ch.now))
            check(0, "typing in a long document");
    }
    check(d->ntext < was * 3, "old copies of the text are dropped");
    check(same_as_fresh(d, p), "and the screen is still right");
    size_t len = 0;
    uint8_t *out = dx_save(e, &len);
    check(out != 0, "the long document saves");
    free(out);
    page_free(p);
    dx_edit_free(e);
    docx_close(d);
    free(b);
}

/* Changing documents that are damaged must not crash either. */
static void test_damaged(const uint8_t *orig, size_t n)
{
    struct zip z;
    if (zip_open(&z, orig, n))
        return;
    static const char *const names[] = { "word/document.xml", "word/styles.xml", "word/numbering.xml",
                                         "word/_rels/document.xml.rels", "[Content_Types].xml" };
    int opened = 0, saved = 0;
    for (int i = 0; i < 1500; i++) {
        int which = (int)rnd(5);
        size_t len = 0;
        uint8_t *part = zip_read(&z, names[which], 1u << 26, &len);
        if (!part)
            continue;
        for (unsigned k = 0, times = 1 + rnd(6); k < times && len > 2; k++) {
            size_t at = rnd((unsigned)len);
            if (rnd(2)) {
                part[at] = (uint8_t)"<>/\"= wp:r"[rnd(10)];
            } else {
                size_t cut = 1 + rnd(30);
                if (at + cut > len)
                    cut = len - at;
                memmove(part + at, part + at + cut, len - at - cut);
                len -= cut;
            }
        }
        struct zip_change change = { names[which], part, len };
        size_t zn = 0;
        uint8_t *hurt = zip_write(&z, &change, 1, &zn);
        free(part);
        struct docx *d = hurt ? open_copy(hurt, zn) : 0;
        free(hurt);
        if (!d)
            continue;
        opened++;
        struct dx_edit *e = dx_edit_new(d);
        struct page_layout *p = page_make(d, WIDTH, 0);
        for (int k = 0; k < 25; k++)
            poke(e, d, 0);
        if (i % 4 == 0 && p)
            page_update(p, 0, 0, 0);
        size_t len2 = 0;
        uint8_t *out = dx_save(e, &len2);
        saved += out != 0;
        free(out);
        page_free(p);
        dx_edit_free(e);
        docx_close(d);
    }
    printf("damaged copies edited: %d opened, %d saved, none crashed\n", opened, saved);
    checks++;
}

int main(int argc, char **argv)
{
    if (argc != 3)
        return 2;
    dir = argv[1];
    out_dir = argv[2];
    size_t n, pn, bn = 0;
    uint8_t *homework = load("homework.docx", &n), *plain = load("plain.docx", &pn);
    uint8_t *blank = dx_blank(&bn);
    check(blank != 0, "a new document");
    test_untouched(homework, n);
    test_one_edit(homework, n);
    test_shapes(homework, n);
    if (blank) {
        keep("blank.docx", blank, bn);
        test_from_nothing(blank, bn, "from-blank.docx");
    }
    test_from_nothing(plain, pn, "from-plain.docx");
    test_random(homework, n);
    test_long();
    test_damaged(homework, n);
    free(homework);
    free(plain);
    free(blank);
    printf("editing: %d checks, %d failed\n", checks, failures);
    return failures != 0;
}

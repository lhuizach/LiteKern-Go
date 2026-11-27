/* LiteSuite's Word reader and layout, checked on the PC (test.sh builds it with
 * the sanitisers).
 *
 *   docx_test DIR            checks the samples make-docx.py wrote there, then
 *                            reads thousands of damaged copies of them
 *   docx_test --show F.docx OUT.ppm   draws a whole document as a picture */
#include "docx.h"
#include "page.h"
#include "kernel/text.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WIDTH 720

static int checks, failures;

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL: %s\n", what);
    }
}

static uint8_t *load(const char *dir, const char *name, size_t *len)
{
    char path[512];
    snprintf(path, sizeof(path), "%s%s%s", dir, dir[0] ? "/" : "", name);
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

static struct docx *open_sample(const char *dir, const char *name, const char **why)
{
    size_t n;
    uint8_t *b = load(dir, name, &n);
    return docx_open(b, n, why);
}

/* The whole text as UTF-8, paragraphs on lines of their own, tables' and boxes' too. */
static char said[2000000];
static size_t nsaid;

static void say_char(uint32_t c)
{
    if (nsaid + 8 < sizeof(said))
        nsaid += (size_t)text_utf8_put(c, said + nsaid);
}

static void say_str(const char *s)
{
    while (*s && nsaid + 8 < sizeof(said))
        said[nsaid++] = *s++;
}

static void say_blocks(const struct docx *d, const struct dx_blocks *list)
{
    for (int i = 0; i < list->n; i++) {
        const struct dx_block *b = &list->v[i];
        if (b->kind == DX_PARA) {
            if (b->label[0]) {
                say_str(b->label);
                say_str(" ");
            }
            for (int r = b->first_run; r < b->first_run + b->nruns; r++)
                for (uint32_t k = 0; k < d->run[r].len; k++)
                    say_char(d->text[d->run[r].start + k]);
            say_str("\n");
        } else if (b->kind == DX_NOTE) {
            say_str("[");
            say_str(b->note);
            say_str("]\n");
        } else if (b->kind == DX_TABLE) {
            for (int r = 0; r < b->table->nrows; r++)
                for (int c = 0; c < b->table->row[r].ncells; c++)
                    say_blocks(d, &b->table->row[r].cell[c].blocks);
        } else if (b->kind == DX_IMAGE) {
            say_str("[picture]\n");
        }
    }
}

static int times(const char *what)
{
    int n = 0;
    for (const char *p = said; (p = strstr(p, what)); p++)
        n++;
    return n;
}

static const struct dx_run *run_with(const struct docx *d, const char *word)
{
    for (int r = 0; r < d->nrun; r++) {
        char u[4096];
        size_t n = 0;
        for (uint32_t k = 0; k < d->run[r].len && n < sizeof(u) - 8; k++)
            n += (size_t)text_utf8_put(d->text[d->run[r].start + k], u + n);
        u[n] = 0;
        if (!strcmp(u, word))
            return &d->run[r];
    }
    return 0;
}

static int has_flags(const struct docx *d, const char *word, int flags)
{
    const struct dx_run *r = run_with(d, word);
    return r && (r->flags & flags) == flags;
}

/* Lays it out and draws every screenful; returns the height. */
static int draw_all(const struct docx *d)
{
    struct page_layout *p = page_make(d, WIDTH, 0);
    if (!p)
        return -1;
    static uint32_t px[WIDTH * 1128];
    struct gfx_surface s = { px, WIDTH, 1128, WIDTH };
    int h = page_height(p);
    for (int y = 0; y < h && y < 60000; y += 1128)
        page_draw(p, &s, y);
    page_draw(p, &s, h - 100);
    page_free(p);
    return h;
}

static void test_homework(const char *dir)
{
    const char *why = "";
    struct docx *d = open_sample(dir, "homework.docx", &why);
    check(d != 0, "homework opens");
    if (!d)
        return;
    nsaid = 0;
    say_blocks(d, &d->body);
    said[nsaid] = 0;
    check(times("Les fleuves de France") == 1, "the title");
    check(times("L\xe2\x80\x99" "eau coule \xc2\xab d\xe2\x80\x99" "est en ouest \xc2\xbb") == 1, "French and curly quotes");
    check(times("C\xc5\x93ur, \xc5\x93uvre, gar\xc3\xa7on, No\xc3\xabl, 12 \xe2\x82\xac.1") == 1, "oe, euro, the footnote's number");
    check(times("DELETED") == 0, "deleted text is gone");
    check(times("Inserted words stay.") == 1, "inserted text is there");
    check(times("hidden") == 0, "hidden text is hidden");
    check(times("\xc3\xa9t\xc3\xa9 & co") == 1, "character references");
    check(times("\xf0\x9f\x98\x80") == 1, "a character the font lacks is kept");
    check(times("\xe2\x80\xa2 L\xe2\x80\x99" "Allier") == 1, "a bullet");
    check(times("\xe2\x80\x93 \xc3\xa0 Tours") == 1, "a second-level bullet");
    check(times("1. Lire la le\xc3\xa7on") == 1 && times("a) la carte") == 1 && times("b) le texte") == 1 &&
          times("2. Faire le tableau") == 1 && times("a) encore a)") == 1 && times("3. Relire") == 1,
          "numbers, and letters that start again");
    check(times("l\xe2\x80\x99oc\xc3\xa9" "an Atlantique") == 1, "a table's text");
    check(times("[picture]") == 2, "two pictures are referred to");
    check(times("[A chart isn't shown here.]") == 1, "a chart is said to be missing");
    check(times("Texte dans un cadre.") == 1, "a text box once, not its fallback too");
    check(times("Avant le cadre. Apr\xc3\xa8s le cadre.") == 1, "nothing is lost around a text box");
    check(times("1. Source : le manuel") == 1, "the footnote");
    check(has_flags(d, "bold", RUN_BOLD), "bold");
    check(has_flags(d, "italic", RUN_ITALIC), "italic");
    check(has_flags(d, "both", RUN_BOLD | RUN_ITALIC), "bold italic");
    check(has_flags(d, "underlined", RUN_UNDERLINE), "underline");
    check(has_flags(d, "struck out", RUN_STRIKE), "strike");
    check(has_flags(d, "La Loire", RUN_BOLD), "a character style");
    check(has_flags(d, "A link", RUN_LINK | RUN_UNDERLINE), "a link");
    const struct dx_run *r = run_with(d, "highlighted");
    check(r && r->back == 0xfff066, "highlight");
    r = run_with(d, "red");
    check(r && r->colour == 0xc00000, "colour");
    r = run_with(d, "big");
    check(r && r->half_points == 36, "size");
    r = run_with(d, "Les fleuves de France");
    check(r && r->half_points == 44 && (r->flags & RUN_BOLD), "the title's style");
    r = run_with(d, "Les affluents");
    check(r && r->half_points == 26 && (r->flags & RUN_BOLD) && r->colour == 0x2e74b5, "a style based on a style");
    check(d->body.v[0].align == DX_CENTRE, "the style's alignment");
    int tables = 0;
    for (int i = 0; i < d->body.n; i++)
        if (d->body.v[i].kind == DX_TABLE) {
            const struct dx_table *t = d->body.v[i].table;
            tables++;
            check(t->ncols == 3 && t->nrows == 4, "the table's shape");
            check(t->nrows == 4 && t->row[2].ncells == 3 && t->row[2].cell[2].merged_up, "a merged cell");
            check(t->nrows == 4 && t->row[3].ncells == 1 && t->row[3].cell[0].span == 3, "a spanning cell");
        }
    check(tables == 1, "one table");
    check(draw_all(d) > 1500, "it lays out and draws");
    docx_close(d);
}

static void test_others(const char *dir)
{
    const char *why = 0;
    struct docx *d = open_sample(dir, "long.docx", &why);
    check(d && d->body.n == 3000 && !d->cut, "3000 paragraphs");
    check(d && draw_all(d) > 100000, "a long document lays out");
    docx_close(d);
    why = 0;
    d = open_sample(dir, "broken.docx", &why);
    check(!d && why && strstr(why, "damaged"), "half a file is refused");
    docx_close(d);
    why = 0;
    d = open_sample(dir, "badxml.docx", &why);
    check(!d && why && strstr(why, "damaged"), "damaged XML is refused");
    docx_close(d);
    why = 0;
    d = open_sample(dir, "old.docx", &why);
    check(!d && why && strstr(why, "password"), "an old or locked file says so");
    docx_close(d);
    why = 0;
    d = open_sample(dir, "deep.docx", &why);
    check(!d || draw_all(d) > 0, "deep nesting doesn't crash");
    docx_close(d);
}

/* --- damaged copies ------------------------------------------------------------------- */

static unsigned seed = 12345;
static unsigned rnd(unsigned n)
{
    seed = seed * 1103515245u + 12345u;
    return (seed >> 8) % n;
}

static void damage(uint8_t *b, size_t *len)
{
    unsigned how = rnd(8) + 1;
    for (unsigned i = 0; i < how && *len > 2; i++) {
        size_t at = rnd((unsigned)*len);
        switch (rnd(4)) {
        case 0:
            b[at] ^= (uint8_t)(1u << rnd(8));
            break;
        case 1: {
            static const char bits[] = "<>/\"=&;w:?!- \0\xff" "9";
            b[at] = (uint8_t)bits[rnd(sizeof(bits) - 1)];
            break;
        }
        case 2: {                                       /* a slice taken out */
            size_t n = rnd(200) + 1;
            if (at + n < *len) {
                memmove(b + at, b + at + n, *len - at - n);
                *len -= n;
            }
            break;
        }
        default: {                                      /* a slice copied over another */
            size_t from = rnd((unsigned)*len), n = rnd(200) + 1;
            if (at + n < *len && from + n < *len)
                memmove(b + at, b + from, n);
        }
        }
    }
}

/* A zip with one part stored as it is, so that damage reaches the XML reader. */
static uint8_t *zip_of(const char *const *names, uint8_t *const *data, const size_t *lens, int n, size_t *out_len)
{
    size_t room = 22;
    for (int i = 0; i < n; i++)
        room += 30 + 46 + 2 * strlen(names[i]) + lens[i];
    uint8_t *z = calloc(1, room), *p = z;
    uint32_t at[8];
    for (int i = 0; i < n; i++) {
        size_t nl = strlen(names[i]);
        at[i] = (uint32_t)(p - z);
        memcpy(p, "PK\3\4", 4);
        p[26] = (uint8_t)nl;
        memcpy(p + 30, names[i], nl);
        memcpy(p + 30 + nl, data[i], lens[i]);
        p += 30 + nl + lens[i];
    }
    uint8_t *dir = p;
    for (int i = 0; i < n; i++) {
        size_t nl = strlen(names[i]);
        memcpy(p, "PK\1\2", 4);
        for (int k = 0; k < 4; k++) {
            p[20 + k] = p[24 + k] = (uint8_t)(lens[i] >> (8 * k));
            p[42 + k] = (uint8_t)(at[i] >> (8 * k));
        }
        p[28] = (uint8_t)nl;
        memcpy(p + 46, names[i], nl);
        p += 46 + nl;
    }
    memcpy(p, "PK\5\6", 4);
    p[10] = (uint8_t)n;
    for (int k = 0; k < 4; k++) {
        p[12 + k] = (uint8_t)((p - dir) >> (8 * k));
        p[16 + k] = (uint8_t)((dir - z) >> (8 * k));
    }
    *out_len = (size_t)(p + 22 - z);
    return z;
}

static void fuzz(const char *dir)
{
    size_t whole_len;
    uint8_t *whole = load(dir, "homework.docx", &whole_len);
    static const char *const names[] = { "word/document.xml", "word/styles.xml", "word/numbering.xml",
                                         "word/_rels/document.xml.rels", "word/footnotes.xml", "word/media/image1.png" };
    uint8_t *part[6];
    size_t part_len[6];
    struct zip z;
    if (zip_open(&z, whole, whole_len))
        exit(2);
    for (int i = 0; i < 6; i++)
        if (!(part[i] = zip_read(&z, names[i], 1 << 24, &part_len[i])))
            exit(2);

    int opened = 0;
    for (int i = 0; i < 1500; i++) {                    /* the zip itself */
        size_t len = whole_len;
        uint8_t *b = malloc(len);
        memcpy(b, whole, len);
        damage(b, &len);
        const char *why = 0;
        uint8_t *exact = realloc(b, len);               /* so reading past the end is caught */
        struct docx *d = docx_open(exact, len, &why);
        if (d && i % 10 == 0)
            draw_all(d);
        opened += d != 0;
        docx_close(d);
    }
    for (int i = 0; i < 6000; i++) {                    /* what's inside it */
        int which = (int)rnd(6);
        uint8_t *copy[6];
        size_t lens[6];
        for (int k = 0; k < 6; k++) {
            copy[k] = part[k];
            lens[k] = part_len[k];
        }
        uint8_t *hurt = malloc(part_len[which] + 1);
        memcpy(hurt, part[which], part_len[which]);
        damage(hurt, &lens[which]);
        copy[which] = hurt;
        size_t len;
        uint8_t *b = zip_of(names, copy, lens, 6, &len);
        const char *why = 0;
        struct docx *d = docx_open(b, len, &why);
        if (d && i % 6 == 0)
            draw_all(d);
        opened += d != 0;
        docx_close(d);
        free(hurt);
    }
    printf("damaged copies: 7500 read, %d of them still opened, none crashed\n", opened);
    checks++;
    for (int i = 0; i < 6; i++)
        free(part[i]);
    free(whole);
}

/* --- a picture of a document ---------------------------------------------------------- */

static int show(const char *path, const char *out)
{
    size_t n;
    uint8_t *b = load("", path, &n);
    const char *why = 0;
    struct docx *d = docx_open(b, n, &why);
    if (!d) {
        printf("%s\n", why);
        return 1;
    }
    struct page_layout *p = page_make(d, WIDTH, 0);
    int h = page_height(p);
    if (h > 6000)
        h = 6000;
    uint32_t *px = malloc((size_t)WIDTH * (size_t)h * 4);
    struct gfx_surface s = { px, WIDTH, h, WIDTH };
    gfx_fill_rect(&s, 0, 0, WIDTH, h, PAGE_PAPER);
    page_draw(p, &s, 0);
    FILE *f = fopen(out, "wb");
    fprintf(f, "P6\n%d %d\n255\n", WIDTH, h);
    for (long i = 0; i < (long)WIDTH * h; i++) {
        uint8_t c[3] = { (uint8_t)(px[i] >> 16), (uint8_t)(px[i] >> 8), (uint8_t)px[i] };
        fwrite(c, 1, 3, f);
    }
    fclose(f);
    printf("%d paragraphs and such, %d px tall\n", d->body.n, page_height(p));
    free(px);
    page_free(p);
    docx_close(d);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 4 && !strcmp(argv[1], "--show"))
        return show(argv[2], argv[3]);
    if (argc != 2)
        return 2;
    test_homework(argv[1]);
    test_others(argv[1]);
    fuzz(argv[1]);
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}

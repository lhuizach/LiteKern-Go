/* LiteSuite's two parts that need no phone: reading and writing text files
 * (apps/litesuite/doc.c) and the editor's buffer (buf.c). Run by test.sh. */
#include "buf.h"
#include "doc.h"
#include "kernel/text.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

static void check(const char *name, int ok)
{
    printf("%s  %s\n", ok ? "PASS" : "FAIL", name);
    failures += !ok;
}

/* Opened and saved: the same bytes? */
static int round_trip(const void *bytes, size_t n, int want_encoding, int want_crlf)
{
    uint32_t *t;
    size_t k, len;
    struct doc_format f;
    if (doc_decode(bytes, n, &t, &k, &f))
        return 0;
    if (want_encoding >= 0 && (f.encoding != want_encoding || f.crlf != want_crlf))
        return 0;
    uint8_t *out = doc_encode(t, k, &f, &len);
    int ok = out && len == n && !memcmp(out, bytes, n);
    free(out);
    free(t);
    return ok;
}

#define RT(name, s, enc, crlf) check(name, round_trip(s, sizeof(s) - 1, enc, crlf))

static void files(void)
{
    RT("empty file", "", DOC_UTF8, 0);
    RT("French UTF-8", "L'\xc5\x93uvre co\xc3\xbbte 5 \xe2\x82\xac \xe2\x80\x94 \xc2\xab oui \xc2\xbb\n", DOC_UTF8, 0);
    RT("emoji and other scripts", "ok \xf0\x9f\x98\x80 \xe4\xb8\xad\n", DOC_UTF8, 0);
    RT("byte order mark", "\xef\xbb\xbfh\xc3\xa9\n", DOC_UTF8_BOM, 0);
    RT("Windows line endings", "a\r\nb\r\n\r\nc", DOC_UTF8, 1);
    RT("a CR before CR LF", "a\r\r\nb\r\n", DOC_UTF8, 1);
    RT("mixed line endings stay mixed", "a\r\nb\nc\r\n", DOC_UTF8, 0);
    RT("old Mac line endings", "a\rb\r", DOC_UTF8, 0);
    RT("Windows-1252", "caf\xe9 \x93quoted\x94 \x80 \x81\x9d\r\n", DOC_CP1252, 1);
    RT("not quite UTF-8", "\xc0\xaf \xed\xa0\x80 \xf4\x90\x80\x80 \xe2\x82", DOC_CP1252, 0);
    RT("UTF-16 little endian", "\xff\xfe" "h\0\r\0\n\0\x3d\xd8\x00\xde", DOC_UTF16LE, 1);
    RT("UTF-16 big endian, half a pair", "\xfe\xff\0h\xd8\x00\0x", DOC_UTF16BE, 0);

    uint32_t *t;
    size_t k, len;
    struct doc_format f;
    check("a zip isn't text", doc_decode((const uint8_t *)"PK\3\4\0\0\0\0", 8, &t, &k, &f) == DOC_NOT_TEXT);
    check("odd UTF-16 isn't text", doc_decode((const uint8_t *)"\xff\xfeh", 3, &t, &k, &f) == DOC_NOT_TEXT);
    doc_decode((const uint8_t *)"caf\xe9", 4, &t, &k, &f);
    uint32_t more[] = { 'c', 'a', 'f', 0xe9, ' ', 0x4e2d };
    uint8_t *out = doc_encode(more, 6, &f, &len);
    check("1252 with a new character it can't hold becomes UTF-8",
          f.encoding == DOC_UTF8 && len == 9 && !memcmp(out, "caf\xc3\xa9 \xe4\xb8\xad", 9));
    free(out);
    free(t);

    /* random bytes: never a crash, and what is taken for text comes back whole */
    int ok = 1;
    static const char alphabet[] = "ab \r\n\t\xc3\xa9\xe2\x82\xac\xf0\x9f\x98\x80\xff\xfe\xef\xbb\xbf\x80\x93\xd8";
    srand(1);
    for (int run = 0; run < 20000 && ok; run++) {
        uint8_t b[64];
        size_t n = (size_t)(rand() % 64);
        for (size_t i = 0; i < n; i++)
            b[i] = (uint8_t)alphabet[rand() % (int)(sizeof(alphabet) - 1)];
        if (!doc_decode(b, n, &t, &k, &f)) {
            out = doc_encode(t, k, &f, &len);
            ok = out && len == n && !memcmp(out, b, n);
            free(out);
            free(t);
        }
    }
    check("20000 random files come back byte for byte", ok);

    char name[64];
    doc_copy_name("Essay.txt", "edited", 1, name, sizeof(name));
    int names = !strcmp(name, "Essay (edited).txt");
    doc_copy_name("Essay (edited).txt", "edited", 2, name, sizeof(name));
    names &= !strcmp(name, "Essay (edited 2).txt");
    doc_copy_name("README", "edited", 1, name, sizeof(name));
    names &= !strcmp(name, "README (edited)");
    doc_copy_name("a very long name that goes on and on and on and on and on.txt", "edited", 12, name, sizeof(name));
    names &= strlen(name) == 63 && !strcmp(name + 63 - 16, " (edited 12).txt");
    check("copy names", names);
}

static int fake_advance(uint32_t c)
{
    return (c == 'w' ? 20 : c == 'i' ? 5 : 10) * 64;
}

/* The lines after an edit must be those of wrapping the whole text afresh. */
static int same_as_fresh(struct buf *b)
{
    static uint32_t copy[100000];
    for (size_t i = 0; i < b->len; i++)
        copy[i] = buf_at(b, i);
    struct buf f;
    if (buf_init(&f, copy, b->len, b->width, fake_advance))
        return 0;
    int ok = f.nlines == b->nlines && !memcmp(f.line, b->line, f.nlines * sizeof(*f.line));
    buf_free(&f);
    return ok;
}

static void editing(void)
{
    static struct buf b;
    const uint32_t hello[] = { 'h', 'i', '\n' };
    buf_init(&b, hello, 3, 100, fake_advance);
    check("a final newline leaves an empty line", b.nlines == 2 && b.line[1] == 3 && !buf_dirty(&b));
    uint32_t c = 'a';
    for (int i = 0; i < 5; i++)
        buf_replace(&b, 3 + (size_t)i, 0, &c, 1);
    check("typing a word is one undo step", b.nundo == 1 && buf_dirty(&b));
    check("undo goes back to unchanged", buf_undo(&b) == 3 && b.len == 3 && !buf_dirty(&b));
    check("redo", buf_redo(&b) == 8 && b.len == 8 && buf_dirty(&b));
    buf_saved(&b);
    buf_replace(&b, 8, 0, &c, 1);
    check("saving ends the step", b.nundo == 2 && buf_undo(&b) == 8 && !buf_dirty(&b));
    buf_free(&b);

    static const uint32_t pool[] = { 'a', 'a', 'a', 'i', 'w', ' ', ' ', '\n', '\t', '\r' };
    int ok = 1, undone = 1;
    srand(2);
    for (int run = 0; run < 150 && ok; run++) {
        uint32_t start[200], ins[40];
        size_t n = (size_t)(rand() % 200);
        for (size_t i = 0; i < n; i++)
            start[i] = pool[rand() % 10];
        buf_init(&b, start, n, 20 + rand() % 150, fake_advance);
        ok = same_as_fresh(&b);
        for (int step = 0; step < 150 && ok; step++) {
            size_t pos = b.len ? (size_t)rand() % (b.len + 1) : 0;
            size_t ndel = rand() % 3 ? 0 : (size_t)rand() % 30;
            if (ndel > b.len - pos)
                ndel = b.len - pos;
            size_t nins = rand() % 2 ? 1 : (size_t)rand() % 40;
            for (size_t i = 0; i < nins; i++)
                ins[i] = pool[rand() % 10];
            if (rand() % 8 == 0)
                buf_undo(&b);
            else if (rand() % 8 == 0)
                buf_redo(&b);
            else
                buf_replace(&b, pos, ndel, ins, nins);
            ok = same_as_fresh(&b);
            for (size_t l = 0; l < b.nlines && ok; l++) {
                size_t last = buf_line_last(&b, l);
                ok = last >= b.line[l] && last <= b.len && buf_pos_at(&b, l, 100000) == last &&
                     (buf_line_of(&b, last) == l || (last == b.len && l + 1 == b.nlines));
            }
        }
        while (buf_undo(&b) >= 0)
            ;
        undone &= b.len == n && (!n || !memcmp(buf_text(&b), start, n * sizeof(*start)));
        buf_free(&b);
    }
    check("random edits: lines match wrapping it all again", ok);
    check("undoing everything gives back the start", undone);
}

int main(void)
{
    files();
    editing();
    printf(failures ? "%d failed\n" : "all passed\n", failures);
    return !!failures;
}

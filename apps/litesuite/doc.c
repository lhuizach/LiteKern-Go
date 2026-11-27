/* LiteSuite's text files (doc.h). No calls to the system here, so
 * tests/litesuite/test.c checks it on its own. */
#include "doc.h"
#include "kernel/text.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Windows-1252's 0x80..0x9F. The five it leaves undefined stand for themselves,
 * so any byte comes back as it was. */
static const uint16_t cp1252[32] = {
    0x20ac, 0x0081, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021, 0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008d,
    0x017d, 0x008f, 0x0090, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x02dc, 0x2122, 0x0161, 0x203a,
    0x0153, 0x009d, 0x017e, 0x0178,
};

/* 0 if all of it is UTF-8; fills t (room for n). */
static int from_utf8(const uint8_t *in, size_t n, uint32_t *t, size_t *count)
{
    size_t i = 0, k = 0;
    while (i < n) {
        uint32_t cp;
        int used = text_utf8_next((const char *)in + i, n - i > 4 ? 4 : (int)(n - i), &cp);
        if (used == 1 && in[i] >= 0x80)
            return -1;
        t[k++] = cp;
        i += (size_t)used;
    }
    *count = k;
    return 0;
}

static void from_utf16(const uint8_t *in, size_t n, int big, uint32_t *t, size_t *count)
{
    size_t k = 0;
    for (size_t i = 0; i + 1 < n; i += 2) {
        uint32_t c = big ? (uint32_t)in[i] << 8 | in[i + 1] : (uint32_t)in[i + 1] << 8 | in[i];
        if (c >= 0xd800 && c < 0xdc00 && i + 3 < n) {
            uint32_t d = big ? (uint32_t)in[i + 2] << 8 | in[i + 3] : (uint32_t)in[i + 3] << 8 | in[i + 2];
            if (d >= 0xdc00 && d < 0xe000) {
                c = 0x10000 + ((c - 0xd800) << 10) + (d - 0xdc00);
                i += 2;
            }
        }
        t[k++] = c;                     /* half a pair on its own is kept as it is */
    }
    *count = k;
}

int doc_decode(const uint8_t *in, size_t n, uint32_t **text, size_t *count, struct doc_format *f)
{
    uint32_t *t = malloc((n + 1) * sizeof(*t));
    size_t k = 0;
    if (!t)
        return DOC_NO_MEMORY;
    f->encoding = DOC_UTF8;
    f->crlf = 0;
    if (n >= 2 && ((in[0] == 0xff && in[1] == 0xfe) || (in[0] == 0xfe && in[1] == 0xff))) {
        if (n & 1)
            goto binary;
        f->encoding = in[0] == 0xff ? DOC_UTF16LE : DOC_UTF16BE;
        from_utf16(in + 2, n - 2, f->encoding == DOC_UTF16BE, t, &k);
    } else {
        int bom = n >= 3 && !memcmp(in, "\xef\xbb\xbf", 3);
        if (!from_utf8(in + 3 * bom, n - 3 * (size_t)bom, t, &k)) {
            f->encoding = bom ? DOC_UTF8_BOM : DOC_UTF8;
        } else {
            f->encoding = DOC_CP1252;
            for (k = 0; k < n; k++)
                t[k] = in[k] >= 0x80 && in[k] < 0xa0 ? cp1252[in[k] - 0x80] : in[k];
        }
    }

    size_t odd = 0, lines = 0, pairs = 0;
    for (size_t i = 0; i < k; i++) {
        if (!t[i])
            goto binary;
        if (t[i] < 32 && t[i] != '\t' && t[i] != '\n' && t[i] != '\r' && t[i] != '\f')
            odd++;
        if (t[i] == '\n') {
            lines++;
            pairs += i && t[i - 1] == '\r';
        }
    }
    if (odd > k / 20)
        goto binary;
    if (lines && pairs == lines) {
        f->crlf = 1;
        size_t to = 0;
        for (size_t i = 0; i < k; i++)
            if (!(t[i] == '\r' && i + 1 < k && t[i + 1] == '\n'))
                t[to++] = t[i];
        k = to;
    }
    *text = t;
    *count = k;
    return 0;
binary:
    free(t);
    return DOC_NOT_TEXT;
}

/* The Windows-1252 byte for c, or -1. */
static int to_cp1252(uint32_t c)
{
    if (c < 0x80 || (c >= 0xa0 && c <= 0xff))
        return (int)c;
    for (int i = 0; i < 32; i++)
        if (cp1252[i] == c)
            return 0x80 + i;
    return -1;
}

static uint8_t *put16(uint8_t *o, uint32_t c, int big)
{
    *o++ = (uint8_t)(big ? c >> 8 : c);
    *o++ = (uint8_t)(big ? c : c >> 8);
    return o;
}

uint8_t *doc_encode(const uint32_t *text, size_t count, struct doc_format *f, size_t *len)
{
    if (f->encoding == DOC_CP1252) {
        int fits = 1;
        for (size_t i = 0; i < count && fits; i++)
            fits = to_cp1252(text[i]) >= 0;
        if (!fits)
            f->encoding = DOC_UTF8;
    }
    int lines = 0;
    for (size_t i = 0; i < count; i++)
        lines += text[i] == '\n';
    /* at most 4 bytes a character, a CR for each line, and a byte order mark */
    uint8_t *out = malloc(count * 4 + (size_t)lines * 2 + 4), *o = out;
    if (!out)
        return 0;
    int wide = f->encoding == DOC_UTF16LE || f->encoding == DOC_UTF16BE, big = f->encoding == DOC_UTF16BE;
    if (wide)
        o = put16(o, 0xfeff, big);
    else if (f->encoding == DOC_UTF8_BOM) {
        memcpy(o, "\xef\xbb\xbf", 3);
        o += 3;
    }
    for (size_t i = 0; i < count; i++) {
        uint32_t c = text[i];
        if (c == '\n' && f->crlf) {
            if (wide)
                o = put16(o, '\r', big);
            else
                *o++ = '\r';
        }
        if (wide) {
            if (c > 0xffff) {
                o = put16(o, 0xd800 + ((c - 0x10000) >> 10), big);
                o = put16(o, 0xdc00 + ((c - 0x10000) & 0x3ff), big);
            } else {
                o = put16(o, c, big);
            }
        } else if (f->encoding == DOC_CP1252) {
            *o++ = (uint8_t)to_cp1252(c);
        } else {
            o += text_utf8_put(c, (char *)o);
        }
    }
    *len = (size_t)(o - out);
    return out;
}

void doc_copy_name(const char *name, const char *tag, int n, char *out, size_t room)
{
    const char *dot = strrchr(name, '.');
    if (!dot || dot == name)
        dot = name + strlen(name);
    size_t stem = (size_t)(dot - name);
    /* a copy of a copy is numbered, not tagged twice */
    char mark[32];
    snprintf(mark, sizeof(mark), " (%s", tag);
    for (const char *p = name; p + strlen(mark) < dot; p++)
        if (!strncmp(p, mark, strlen(mark)) && dot[-1] == ')') {
            stem = (size_t)(p - name);
            break;
        }
    char end[96];
    if (n > 1)
        snprintf(end, sizeof(end), " (%s %d)%.40s", tag, n, dot);
    else
        snprintf(end, sizeof(end), " (%s)%.40s", tag, dot);
    if (stem + strlen(end) + 1 > room)
        stem = room > strlen(end) + 1 ? room - strlen(end) - 1 : 0;
    snprintf(out, room, "%.*s%s", (int)stem, name, end);
}

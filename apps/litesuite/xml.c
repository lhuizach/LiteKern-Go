/* A small XML reader (xml.h). */
#include "xml.h"
#include "kernel/text.h"

#include <string.h>

void xml_init(struct xml *x, const void *data, size_t len)
{
    memset(x, 0, sizeof(*x));
    x->p = data;
    x->end = x->p + len;
}

static int space(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

/* Past the next `mark`; 0 if there is none. */
static int skip_past(struct xml *x, const char *mark)
{
    size_t n = strlen(mark);
    for (; (size_t)(x->end - x->p) >= n; x->p++)
        if (!memcmp(x->p, mark, n)) {
            x->p += n;
            return 1;
        }
    return 0;
}

static struct xml_slice name_at(struct xml *x)
{
    struct xml_slice s = { x->p, 0 };
    while (x->p < x->end && !space(*x->p) && *x->p != '>' && *x->p != '/' && *x->p != '=' && *x->p != '<')
        x->p++;
    s.n = (int)(x->p - s.p);
    return s;
}

static enum xml_kind broken(struct xml *x)
{
    x->broken = 1;
    x->p = x->end;
    return XML_ERROR;
}

enum xml_kind xml_next(struct xml *x)
{
    if (x->broken)
        return XML_ERROR;
    if (x->closing) {
        x->closing = 0;
        x->depth--;
        return XML_END;
    }
    for (;;) {
        if (x->p >= x->end)
            return x->depth ? broken(x) : XML_EOF;
        if (*x->p != '<') {
            const char *from = x->p;
            while (x->p < x->end && *x->p != '<')
                x->p++;
            if (!x->depth)
                continue;
            x->text = (struct xml_slice){ from, (int)(x->p - from) };
            x->cdata = 0;
            return XML_TEXT;
        }
        size_t left = (size_t)(x->end - x->p);
        if (left >= 4 && !memcmp(x->p, "<!--", 4)) {
            x->p += 4;
            if (!skip_past(x, "-->"))
                return broken(x);
            continue;
        }
        if (left >= 9 && !memcmp(x->p, "<![CDATA[", 9)) {
            const char *from = x->p += 9;
            if (!skip_past(x, "]]>"))
                return broken(x);
            x->text = (struct xml_slice){ from, (int)(x->p - from) - 3 };
            x->cdata = 1;
            return XML_TEXT;
        }
        if (left >= 2 && x->p[1] == '?') {
            if (!skip_past(x, "?>"))
                return broken(x);
            continue;
        }
        if (left >= 2 && x->p[1] == '!')
            return broken(x);                   /* a DOCTYPE: Word writes none */
        if (left >= 2 && x->p[1] == '/') {
            x->p += 2;
            x->name = name_at(x);
            if (!skip_past(x, ">") || !x->depth)
                return broken(x);
            x->depth--;
            return XML_END;
        }
        x->p++;
        x->name = name_at(x);
        x->nattr = 0;
        if (!x->name.n || x->depth >= XML_DEPTH)
            return broken(x);
        for (;;) {
            while (x->p < x->end && space(*x->p))
                x->p++;
            if (x->p >= x->end)
                return broken(x);
            if (*x->p == '>') {
                x->p++;
                x->depth++;
                return XML_START;
            }
            if (*x->p == '/') {
                if (x->end - x->p < 2 || x->p[1] != '>')
                    return broken(x);
                x->p += 2;
                x->depth++;
                x->closing = 1;
                return XML_START;
            }
            struct xml_slice a = name_at(x);
            while (x->p < x->end && space(*x->p))
                x->p++;
            if (!a.n || x->p >= x->end || *x->p != '=')
                return broken(x);
            x->p++;
            while (x->p < x->end && space(*x->p))
                x->p++;
            if (x->p >= x->end || (*x->p != '"' && *x->p != '\''))
                return broken(x);
            char quote = *x->p++;
            const char *from = x->p;
            while (x->p < x->end && *x->p != quote)
                x->p++;
            if (x->p >= x->end)
                return broken(x);
            if (x->nattr < XML_ATTRS) {
                x->attr[x->nattr] = a;
                x->value[x->nattr++] = (struct xml_slice){ from, (int)(x->p - from) };
            }
            x->p++;
        }
    }
}

int xml_child(struct xml *x, int depth)
{
    for (;;) {
        enum xml_kind k = xml_next(x);
        if (k == XML_START && x->depth == depth + 1)
            return 1;
        if ((k == XML_END && x->depth < depth) || k == XML_EOF || k == XML_ERROR)
            return 0;
    }
}

int xml_is(const struct xml *x, const char *name)
{
    return (int)strlen(name) == x->name.n && !memcmp(name, x->name.p, (size_t)x->name.n);
}

int xml_char(struct xml_slice s, int *at, int raw, uint32_t *cp)
{
    int i = *at;
    if (i >= s.n)
        return 0;
    if (!raw && s.p[i] == '&') {
        int end = i + 1;
        while (end < s.n && end - i < 12 && s.p[end] != ';')
            end++;
        if (end < s.n && s.p[end] == ';') {
            const char *e = s.p + i + 1;
            int n = end - i - 1;
            uint32_t v = 0;
            if (n == 3 && !memcmp(e, "amp", 3))
                v = '&';
            else if (n == 2 && !memcmp(e, "lt", 2))
                v = '<';
            else if (n == 2 && !memcmp(e, "gt", 2))
                v = '>';
            else if (n == 4 && !memcmp(e, "quot", 4))
                v = '"';
            else if (n == 4 && !memcmp(e, "apos", 4))
                v = '\'';
            else if (n > 1 && e[0] == '#') {
                int hex = e[1] == 'x';
                for (int k = 1 + hex; k < n && v <= 0x10ffff; k++) {
                    int d = e[k] >= '0' && e[k] <= '9' ? e[k] - '0' :
                            hex && (e[k] | 32) >= 'a' && (e[k] | 32) <= 'f' ? (e[k] | 32) - 'a' + 10 : -1;
                    v = d < 0 ? 0x110000 : v * (hex ? 16 : 10) + (uint32_t)d;
                }
                if (v > 0x10ffff)
                    v = 0;
            }
            if (v) {
                *cp = v;
                *at = end + 1;
                return 1;
            }
        }
    }
    *at = i + text_utf8_next(s.p + i, s.n - i, cp);
    return 1;
}

static int decode(struct xml_slice s, int raw, char *out, int room)
{
    int at = 0, n = 0;
    uint32_t cp;
    while (xml_char(s, &at, raw, &cp)) {
        char u[4];
        int len = text_utf8_put(cp, u);
        if (n + len >= room)
            break;
        memcpy(out + n, u, (size_t)len);
        n += len;
    }
    out[n] = 0;
    return n;
}

int xml_attr(const struct xml *x, const char *name, char *out, int room)
{
    int len = (int)strlen(name);
    for (int i = 0; i < x->nattr; i++)
        if (x->attr[i].n == len && !memcmp(x->attr[i].p, name, (size_t)len)) {
            decode(x->value[i], 0, out, room);
            return 1;
        }
    out[0] = 0;
    return 0;
}

long xml_attr_num(const struct xml *x, const char *name, long otherwise)
{
    char v[24];
    if (!xml_attr(x, name, v, sizeof(v)))
        return otherwise;
    int i = v[0] == '-';
    long n = 0;
    if (v[i] < '0' || v[i] > '9')
        return otherwise;
    for (; v[i] >= '0' && v[i] <= '9'; i++)
        if (n < 100000000000L)
            n = n * 10 + (v[i] - '0');
    return v[0] == '-' ? -n : n;
}

/* Reading and writing a zip file (zip.h). */
#include "zip.h"
#include "kernel/deflate.h"
#include "kernel/inflate.h"

#include <stdlib.h>
#include <string.h>

static uint32_t le16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
static uint32_t le32(const uint8_t *p) { return le16(p) | le16(p + 2) << 16; }

int zip_open(struct zip *z, const uint8_t *data, size_t len)
{
    memset(z, 0, sizeof(*z));
    if (len < 22)
        return -1;
    /* the end record is last, after at most 64 KB of comment */
    size_t lowest = len > 22 + 65535 ? len - 22 - 65535 : 0;
    for (size_t at = len - 22;; at--) {
        if (le32(data + at) == 0x06054b50) {
            size_t count = le16(data + at + 10), size = le32(data + at + 12), dir = le32(data + at + 16);
            if (dir <= at && size <= at - dir) {
                z->data = data;
                z->len = len;
                z->dir = dir;
                z->entries = (unsigned)count;
                return 0;
            }
        }
        if (at == lowest)
            return -1;
    }
}

uint8_t *zip_read(const struct zip *z, const char *name, size_t limit, size_t *len)
{
    size_t at = z->dir, want = strlen(name);
    for (unsigned i = 0; i < z->entries; i++) {
        if (at > z->len || z->len - at < 46 || le32(z->data + at) != 0x02014b50)
            return 0;
        const uint8_t *e = z->data + at;
        size_t nlen = le16(e + 28), skip = 46 + nlen + le16(e + 30) + le16(e + 32);
        if (z->len - at < skip)
            return 0;
        if (nlen == want && !memcmp(e + 46, name, want)) {
            uint32_t flags = le16(e + 8), method = le16(e + 10), packed = le32(e + 20), size = le32(e + 24);
            size_t local = le32(e + 42);
            if ((flags & 1) || size > limit || size == 0xffffffffu || packed == 0xffffffffu)
                return 0;
            if (local > z->len || z->len - local < 30 || le32(z->data + local) != 0x04034b50)
                return 0;
            size_t data = local + 30 + le16(z->data + local + 26) + le16(z->data + local + 28);
            if (data > z->len || z->len - data < packed)
                return 0;
            uint8_t *out = malloc((size_t)size + 1);
            if (!out)
                return 0;
            if (method == 0 && packed == size) {
                memcpy(out, z->data + data, size);
            } else if (method != 8 || inflate_raw(z->data + data, packed, out, size) != (int)size) {
                free(out);
                return 0;
            }
            out[size] = 0;
            *len = size;
            return out;
        }
        at += skip;
    }
    return 0;
}

/* --- writing -------------------------------------------------------------------------- */

static uint32_t crc32_of(const uint8_t *p, size_t n)
{
    static uint32_t table[256];
    if (!table[1])
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++)
                c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
    uint32_t c = 0xffffffffu;
    while (n--)
        c = table[(c ^ *p++) & 255] ^ (c >> 8);
    return c ^ 0xffffffffu;
}

struct out {
    uint8_t *v;
    size_t n, cap;
    int failed;
};

static void put(struct out *o, const void *data, size_t n)
{
    if (o->failed)
        return;
    if (n > o->cap - o->n) {
        size_t cap = (o->n + n) * 2 + 4096;
        uint8_t *v = realloc(o->v, cap);
        if (!v) {
            o->failed = 1;
            return;
        }
        o->v = v;
        o->cap = cap;
    }
    if (n)
        memcpy(o->v + o->n, data, n);
    o->n += n;
}

static void put16(struct out *o, uint32_t v)
{
    uint8_t b[2] = { (uint8_t)v, (uint8_t)(v >> 8) };
    put(o, b, 2);
}

static void put32(struct out *o, uint32_t v)
{
    put16(o, v);
    put16(o, v >> 16);
}

/* One file in the new zip, as both of its headers need it. */
struct entry {
    uint32_t flags, method, time, crc, packed, size, offset;
    const uint8_t *name;
    size_t nlen;
};

static void local_header(struct out *o, const struct entry *e)
{
    put32(o, 0x04034b50);
    put16(o, 20);
    put16(o, e->flags);
    put16(o, e->method);
    put32(o, e->time);
    put32(o, e->crc);
    put32(o, e->packed);
    put32(o, e->size);
    put16(o, (uint32_t)e->nlen);
    put16(o, 0);
    put(o, e->name, e->nlen);
}

static void central_header(struct out *o, const struct entry *e)
{
    put32(o, 0x02014b50);
    put16(o, 20);
    put16(o, 20);
    put16(o, e->flags);
    put16(o, e->method);
    put32(o, e->time);
    put32(o, e->crc);
    put32(o, e->packed);
    put32(o, e->size);
    put16(o, (uint32_t)e->nlen);
    put16(o, 0);                                /* extra, comment, disk, attributes */
    put16(o, 0);
    put16(o, 0);
    put16(o, 0);
    put32(o, 0);
    put32(o, e->offset);
    put(o, e->name, e->nlen);
}

/* New contents into o: packed, with its local header; e is filled in. */
static void put_new(struct out *o, struct entry *e, const struct zip_change *c, void *work)
{
    size_t room = c->len + c->len / 64 + 1024;
    uint8_t *packed = malloc(room);
    int n = packed ? deflate_raw(c->data, c->len, packed, room, work) : -1;
    if (n < 0 || c->len > 0x7fffffff) {
        free(packed);
        o->failed = 1;
        return;
    }
    e->flags = 0;
    e->method = 8;
    e->crc = crc32_of(c->data, c->len);
    e->packed = (uint32_t)n;
    e->size = (uint32_t)c->len;
    e->offset = (uint32_t)o->n;
    local_header(o, e);
    put(o, packed, (size_t)n);
    free(packed);
}

uint8_t *zip_write(const struct zip *z, const struct zip_change *change, int nchanges, size_t *len)
{
    unsigned old = z ? z->entries : 0;
    struct entry *e = calloc((size_t)old + (size_t)nchanges + 1, sizeof(*e));
    char *used = calloc((size_t)nchanges + 1, 1);
    void *work = malloc(DEFLATE_WORK);
    struct out o = { 0, 0, 0, !e || !used || !work };
    unsigned count = 0;
    size_t at = z ? z->dir : 0;
    for (unsigned i = 0; i < old && !o.failed; i++) {
        if (at > z->len || z->len - at < 46 || le32(z->data + at) != 0x02014b50) {
            o.failed = 1;
            break;
        }
        const uint8_t *c = z->data + at;
        size_t nlen = le16(c + 28), skip = 46 + nlen + le16(c + 30) + le16(c + 32);
        if (z->len - at < skip) {
            o.failed = 1;
            break;
        }
        at += skip;
        int k = 0;
        while (k < nchanges && !(strlen(change[k].name) == nlen && !memcmp(change[k].name, c + 46, nlen)))
            k++;
        if (k < nchanges && !change[k].data) {  /* left out */
            used[k] = 1;
            continue;
        }
        struct entry *n = &e[count++];
        n->name = c + 46;
        n->nlen = nlen;
        n->time = le32(c + 12);
        if (k < nchanges) {
            used[k] = 1;
            put_new(&o, n, &change[k], work);
            continue;
        }
        n->flags = le16(c + 8) & ~8u;           /* the sizes go in the header, not after the data */
        n->method = le16(c + 10);
        n->crc = le32(c + 16);
        n->packed = le32(c + 20);
        n->size = le32(c + 24);
        size_t local = le32(c + 42);
        if (n->packed == 0xffffffffu || local > z->len || z->len - local < 30 || le32(z->data + local) != 0x04034b50) {
            o.failed = 1;
            break;
        }
        size_t data = local + 30 + le16(z->data + local + 26) + le16(z->data + local + 28);
        if (data > z->len || z->len - data < n->packed) {
            o.failed = 1;
            break;
        }
        n->offset = (uint32_t)o.n;
        local_header(&o, n);
        put(&o, z->data + data, n->packed);
    }
    for (int k = 0; k < nchanges && !o.failed; k++) {
        if (used[k] || !change[k].data)
            continue;
        struct entry *n = &e[count++];
        n->name = (const uint8_t *)change[k].name;
        n->nlen = strlen(change[k].name);
        n->time = 0x00210000;                   /* 1 January 1980: no date */
        put_new(&o, n, &change[k], work);
    }
    size_t dir = o.n;
    for (unsigned i = 0; i < count && !o.failed; i++)
        central_header(&o, &e[i]);
    size_t dir_len = o.n - dir;
    put32(&o, 0x06054b50);
    put32(&o, 0);
    put16(&o, count);
    put16(&o, count);
    put32(&o, (uint32_t)dir_len);
    put32(&o, (uint32_t)dir);
    put16(&o, 0);
    free(e);
    free(used);
    free(work);
    if (o.failed || count > 0xffff) {
        free(o.v);
        return 0;
    }
    *len = o.n;
    return o.v;
}

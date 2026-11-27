/* Reading a zip file (zip.h). */
#include "zip.h"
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

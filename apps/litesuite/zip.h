/* A zip file held in memory (a .docx is one): reading it, and writing a copy
 * with some of its files changed. Every offset and length in it is checked: a
 * damaged or hostile file only makes a call fail. */
#ifndef LITESUITE_ZIP_H
#define LITESUITE_ZIP_H

#include <stddef.h>
#include <stdint.h>

struct zip {
    const uint8_t *data;
    size_t len;
    size_t dir;                 /* the central directory's offset */
    unsigned entries;
};

/* 0, or -1: not a zip we can read. */
int zip_open(struct zip *z, const uint8_t *data, size_t len);

/* One file out of it: malloc'd, *len bytes and then a NUL. NULL if it isn't
 * there, is damaged or encrypted, or is bigger than `limit`. */
uint8_t *zip_read(const struct zip *z, const char *name, size_t limit, size_t *len);

/* A file's new contents. */
struct zip_change {
    const char *name;
    const uint8_t *data;
    size_t len;
};

/* A copy of z with those files replaced, added at the end if it hadn't them, or
 * left out (data NULL).
 * Every other file's packed bytes are copied as they are. z may be NULL: a new
 * zip of just these. malloc'd, *len bytes; NULL if it can't. */
uint8_t *zip_write(const struct zip *z, const struct zip_change *change, int nchanges, size_t *len);

#endif

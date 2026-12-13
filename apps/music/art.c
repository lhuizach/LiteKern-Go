/* Music's album art and ID3 tags (art.h). Every size read from a file is checked against what's there. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "apps/files/image.h"
#include "apps/music/art.h"
#include "kernel/gfx.h"
#include "kernel/gfx.h"
#include "kernel/text.h"
#include "sdk/kern86.h"

#define TAG_MAX (6u * 1024 * 1024)      /* an ID3 tag, or a picture file, larger than this isn't read */
#define DECODE_MAX (64u * 1024 * 1024)  /* what a decode may take: a 3000 x 3000 cover fits */

/* The decoder's memory: each block kept, all let go after the picture is scaled down. */
#define BLOCKS 64
static void *blocks[BLOCKS];
static int nblocks;
static uint32_t taken;

static void *take(uint32_t n)
{
    if (nblocks == BLOCKS || n > DECODE_MAX - taken)
        return 0;
    void *p = calloc(1, n ? n : 1);
    if (p) {
        blocks[nblocks++] = p;
        taken += n;
    }
    return p;
}

static void let_go(void)
{
    while (nblocks > 0)
        free(blocks[--nblocks]);
    taken = 0;
}

static void still_here(void)
{
    k86_uptime_ms();                    /* any system call tells the watchdog */
}

static int decode(const uint8_t *data, uint32_t len, uint32_t *out, int side)
{
    struct image im;
    const char *why;
    image_busy = still_here;
    if (image_decode(data, len, take, &im, &why) || im.w <= 0 || im.h <= 0) {
        let_go();
        return -1;
    }
    int sq = im.w < im.h ? im.w : im.h;
    const uint32_t *src = im.px + (size_t)((im.h - sq) / 2) * (size_t)im.w + (im.w - sq) / 2;
    if (sq >= side) {
        gfx_scale_argb(src, sq, sq, im.w, out, side, side);
    } else {                            /* a small one, made bigger: smoothed between its pixels */
        for (int y = 0; y < side; y++) {
            int fy = y * (sq - 1) * 256 / (side - 1), y0 = fy >> 8, y1 = y0 + 1 < sq ? y0 + 1 : y0;
            for (int x = 0; x < side; x++) {
                int fx = x * (sq - 1) * 256 / (side - 1), x0 = fx >> 8, x1 = x0 + 1 < sq ? x0 + 1 : x0;
                uint32_t top = gfx_mix(src[y0 * im.w + x1], src[y0 * im.w + x0], (uint32_t)(fx & 255));
                uint32_t bot = gfx_mix(src[y1 * im.w + x1], src[y1 * im.w + x0], (uint32_t)(fx & 255));
                out[y * side + x] = gfx_mix(bot, top, (uint32_t)(fy & 255));
            }
        }
    }
    for (int i = 0; i < side * side; i++)
        out[i] |= 0xff000000u;
    let_go();
    return 0;
}

/* The ID3v2 tag at the front of path, in memory; 0 if there's none. */
static uint8_t *read_tag(const char *path, uint32_t *len, int *version)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    uint8_t h[10];
    uint8_t *buf = 0;
    if (fread(h, 1, 10, f) == 10 && !memcmp(h, "ID3", 3) && h[3] >= 2 && h[3] <= 4 && !(h[5] & 0x40)) {
        uint32_t n = (uint32_t)(h[6] & 0x7f) << 21 | (uint32_t)(h[7] & 0x7f) << 14 |
                     (uint32_t)(h[8] & 0x7f) << 7 | (uint32_t)(h[9] & 0x7f);
        if (n && n <= TAG_MAX && (buf = malloc(n))) {
            *len = (uint32_t)fread(buf, 1, n, f);
            *version = h[3];
        }
    }
    fclose(f);
    return buf;
}

/* The next frame from *at: its id (3 or 4 letters), contents and length. 0 at the end. */
static int next_frame(const uint8_t *tag, uint32_t len, int version, uint32_t *at, char id[5],
                      const uint8_t **body, uint32_t *n)
{
    uint32_t head = version == 2 ? 6 : 10, idn = version == 2 ? 3 : 4;
    if (*at > len || len - *at < head || !tag[*at])
        return 0;
    const uint8_t *p = tag + *at;
    memcpy(id, p, idn);
    id[idn] = '\0';
    uint32_t sz = version == 2 ? (uint32_t)p[3] << 16 | (uint32_t)p[4] << 8 | p[5]
                : version == 3 ? (uint32_t)p[4] << 24 | (uint32_t)p[5] << 16 | (uint32_t)p[6] << 8 | p[7]
                : (uint32_t)(p[4] & 0x7f) << 21 | (uint32_t)(p[5] & 0x7f) << 14 |
                  (uint32_t)(p[6] & 0x7f) << 7 | (uint32_t)(p[7] & 0x7f);
    if (!sz || sz > len - *at - head)
        return 0;
    *body = p + head;
    *n = sz;
    *at += head + sz;
    return 1;
}

/* A text frame (its first byte says the encoding) into the GUI font's bytes. */
static void text_of(const uint8_t *p, uint32_t n, char *out, int max)
{
    int enc = p[0], o = 0, big = enc == 2;
    uint32_t i = 1;
    if (enc == 1 && n >= 3) {           /* UTF-16 with a byte order mark */
        big = p[1] == 0xfe;
        i = 3;
    }
    while (i < n && o < max - 1) {
        uint32_t cp;
        if (enc == 1 || enc == 2) {
            if (i + 1 >= n)
                break;
            cp = big ? (uint32_t)p[i] << 8 | p[i + 1] : (uint32_t)p[i + 1] << 8 | p[i];
            i += 2;
        } else if (enc == 3) {
            i += (uint32_t)text_utf8_next((const char *)p + i, (int)(n - i), &cp);
        } else {
            cp = p[i++];
        }
        if (!cp)
            break;
        int b = text_byte(cp);
        out[o++] = (char)(b < 0 ? '?' : b);
    }
    out[o] = '\0';
}

void art_read_tags(const char *path, struct art_tags *out)
{
    out->artist[0] = out->album[0] = '\0';
    uint32_t len = 0, at = 0, n;
    int v = 0;
    uint8_t *tag = read_tag(path, &len, &v);
    if (!tag)
        return;
    char id[5];
    const uint8_t *body;
    while (next_frame(tag, len, v, &at, id, &body, &n)) {
        if (!strcmp(id, "TPE1") || !strcmp(id, "TP1"))
            text_of(body, n, out->artist, sizeof(out->artist));
        else if (!strcmp(id, "TALB") || !strcmp(id, "TAL"))
            text_of(body, n, out->album, sizeof(out->album));
    }
    free(tag);
}

/* APIC: encoding, MIME type (in 2.2 three letters), picture type, description, then the picture. */
static int from_tag(const char *path, uint32_t *out, int side)
{
    uint32_t len = 0, at = 0, n, pic_n = 0;
    int v = 0, found = -1;
    uint8_t *tag = read_tag(path, &len, &v);
    if (!tag)
        return -1;
    char id[5];
    const uint8_t *body, *pic = 0;
    while (next_frame(tag, len, v, &at, id, &body, &n)) {
        if (strcmp(id, v == 2 ? "PIC" : "APIC") || n < 6)
            continue;
        int enc = body[0];
        uint32_t i = 1;
        if (v == 2) {
            i += 3;
        } else {
            while (i < n && body[i])
                i++;
            i++;
        }
        if (i >= n)
            continue;
        int kind = body[i++];
        if (enc == 1 || enc == 2) {
            while (i + 1 < n && (body[i] || body[i + 1]))
                i += 2;
            i += 2;
        } else {
            while (i < n && body[i])
                i++;
            i++;
        }
        if (i < n && (!pic || kind == 3)) {     /* the front cover, else the first */
            pic = body + i;
            pic_n = n - i;
        }
    }
    if (pic)
        found = decode(pic, pic_n, out, side);
    free(tag);
    return found;
}

int art_load_file(const char *path, uint32_t *out, int side)
{
    struct stat st;
    if (stat(path, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 || st.st_size > (off_t)TAG_MAX)
        return -1;
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    uint8_t *data = malloc((size_t)st.st_size);
    int r = -1;
    if (data) {
        size_t got = fread(data, 1, (size_t)st.st_size, f);
        r = decode(data, (uint32_t)got, out, side);
        free(data);
    }
    fclose(f);
    return r;
}

int art_load_song(const char *path, uint32_t *out, int side)
{
    if (!from_tag(path, out, side))
        return 0;
    static const char *const ext[] = { "jpg", "png", "jpeg" }, *const shared[] = { "cover", "folder" };
    char p[512];
    const char *dot = strrchr(path, '.'), *slash = strrchr(path, '/');
    if (!dot || !slash || dot < slash)
        return -1;
    for (int i = 0; i < 3; i++) {
        snprintf(p, sizeof(p), "%.*s.%s", (int)(dot - path), path, ext[i]);
        if (!art_load_file(p, out, side))
            return 0;
    }
    for (int k = 0; k < 2; k++)
        for (int i = 0; i < 3; i++) {
            snprintf(p, sizeof(p), "%.*s/%s.%s", (int)(slash - path), path, shared[k], ext[i]);
            if (!art_load_file(p, out, side))
                return 0;
        }
    return -1;
}

void art_placeholder(const char *name, uint32_t *out, int side)
{
    static const uint32_t pair[][2] = {
        { 0x7b4dd6, 0x2a1a5e }, { 0x1f8f8a, 0x0b3440 }, { 0xd9603b, 0x5a1a2c }, { 0x2f6fd0, 0x14204f },
        { 0xc23f7a, 0x3d1248 }, { 0x4c9a3f, 0x10362a }, { 0xc99328, 0x5c2a10 }, { 0x5a6a80, 0x1a2130 },
    };
    uint32_t h = 5381;
    for (const char *s = name; *s; s++)
        h = h * 33 + (uint8_t)*s;
    uint32_t a = pair[h % 8][0], b = pair[h % 8][1];
    for (int y = 0; y < side; y++)
        for (int x = 0; x < side; x++)
            out[y * side + x] = 0xff000000u | gfx_mix(b, a, (uint32_t)((x + y) * 255 / (2 * side - 1)));
    /* two joined quavers, in a 100 x 100 space */
    for (int y = 0; y < side; y++)
        for (int x = 0; x < side; x++) {
            int u = x * 1000 / side, v = y * 1000 / side;
            int dx1 = u - 388, dy1 = v - 645, dx2 = u - 618, dy2 = v - 595;
            int note = dx1 * dx1 * 9 + dy1 * dy1 * 16 <= 68 * 68 * 9 + 0 || dx2 * dx2 * 9 + dy2 * dy2 * 16 <= 68 * 68 * 9;
            note |= u >= 428 && u < 456 && v >= 360 && v < 645;
            note |= u >= 658 && u < 686 && v >= 310 && v < 595;
            int beam = 360 - (u - 428) * 50 / 230;
            note |= u >= 428 && u < 686 && v >= beam && v < beam + 70;
            if (note)
                out[y * side + x] = 0xff000000u | gfx_mix(0xffffff, out[y * side + x], 200);
        }
}

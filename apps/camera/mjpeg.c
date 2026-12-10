/* Camera: a baseline JPEG encoder (4:2:0, the standard Huffman tables) and an AVI writer, for video.
 * Written for this project; nothing is copied. The DCT is a plain float matrix product: a block takes
 * about a thousand multiply-adds, and a 360x640 frame has 5400 of them. */
#include "mjpeg.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* --- the JPEG ------------------------------------------------------------------------------ */

static const uint8_t zigzag[64] = {
    0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48,
    41, 34, 27, 20, 13, 6, 7, 14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15,
    23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63
};

static const uint8_t base_luma[64] = {
    16, 11, 10, 16, 24, 40, 51, 61, 12, 12, 14, 19, 26, 58, 60, 55, 14, 13, 16, 24, 40, 57, 69, 56, 14, 17, 22,
    29, 51, 87, 80, 62, 18, 22, 37, 56, 68, 109, 103, 77, 24, 35, 55, 64, 81, 104, 113, 92, 49, 64, 78, 87,
    103, 121, 120, 101, 72, 92, 95, 98, 112, 100, 103, 99
};

static const uint8_t base_chroma[64] = {
    17, 18, 24, 47, 99, 99, 99, 99, 18, 21, 26, 66, 99, 99, 99, 99, 24, 26, 56, 99, 99, 99, 99, 99, 47, 66, 99,
    99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99, 99, 99
};

static const uint8_t dc_luma_bits[16] = { 0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0 };
static const uint8_t dc_chroma_bits[16] = { 0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0 };
static const uint8_t dc_vals[12] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 };

static const uint8_t ac_luma_bits[16] = { 0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 0x7d };
static const uint8_t ac_luma_vals[162] = {
    0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07, 0x22, 0x71,
    0x14, 0x32, 0x81, 0x91, 0xa1, 0x08, 0x23, 0x42, 0xb1, 0xc1, 0x15, 0x52, 0xd1, 0xf0, 0x24, 0x33, 0x62, 0x72,
    0x82, 0x09, 0x0a, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x34, 0x35, 0x36, 0x37,
    0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59,
    0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x83,
    0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3,
    0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3,
    0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe1, 0xe2,
    0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa
};

static const uint8_t ac_chroma_bits[16] = { 0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 0x77 };
static const uint8_t ac_chroma_vals[162] = {
    0x00, 0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21, 0x31, 0x06, 0x12, 0x41, 0x51, 0x07, 0x61, 0x71, 0x13, 0x22,
    0x32, 0x81, 0x08, 0x14, 0x42, 0x91, 0xa1, 0xb1, 0xc1, 0x09, 0x23, 0x33, 0x52, 0xf0, 0x15, 0x62, 0x72, 0xd1,
    0x0a, 0x16, 0x24, 0x34, 0xe1, 0x25, 0xf1, 0x17, 0x18, 0x19, 0x1a, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x35, 0x36,
    0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58,
    0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a,
    0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a,
    0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba,
    0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda,
    0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa
};

struct huff {
    uint16_t code[256];
    uint8_t size[256];
};

static void huff_make(struct huff *h, const uint8_t *bits, const uint8_t *vals)
{
    unsigned code = 0;
    int k = 0;
    memset(h, 0, sizeof(*h));
    for (int len = 1; len <= 16; len++) {
        for (int i = 0; i < bits[len - 1]; i++, k++) {
            h->code[vals[k]] = (uint16_t)code++;
            h->size[vals[k]] = (uint8_t)len;
        }
        code <<= 1;
    }
}

static struct huff dc_l, dc_c, ac_l, ac_c;
static float cosm[8][8];                 /* cosm[u][x]: the DCT's matrix */
static float rq_l[64], rq_c[64];         /* 1 / the quantiser, in natural order */
static uint8_t q_l[64], q_c[64];         /* the quantisers, in natural order */
static int tables_q;

static void tables(int quality)
{
    if (tables_q == quality)
        return;
    if (!tables_q) {
        huff_make(&dc_l, dc_luma_bits, dc_vals);
        huff_make(&dc_c, dc_chroma_bits, dc_vals);
        huff_make(&ac_l, ac_luma_bits, ac_luma_vals);
        huff_make(&ac_c, ac_chroma_bits, ac_chroma_vals);
        for (int u = 0; u < 8; u++)
            for (int x = 0; x < 8; x++)
                cosm[u][x] = (float)((u ? 0.5 : 0.5 * 0.70710678118654752) * cos((2 * x + 1) * u * 3.14159265358979323846 / 16));
    }
    int scale = quality < 50 ? 5000 / quality : 200 - 2 * quality;
    for (int i = 0; i < 64; i++) {
        int l = (base_luma[i] * scale + 50) / 100, c = (base_chroma[i] * scale + 50) / 100;
        q_l[i] = (uint8_t)(l < 1 ? 1 : l > 255 ? 255 : l);
        q_c[i] = (uint8_t)(c < 1 ? 1 : c > 255 ? 255 : c);
        rq_l[i] = 1.0f / q_l[i];
        rq_c[i] = 1.0f / q_c[i];
    }
    tables_q = quality;
}

struct out {
    uint8_t *p;
    size_t n, cap;
    int over;
    uint32_t acc;
    int bits;
};

static void put_byte(struct out *o, unsigned b)
{
    if (o->n < o->cap)
        o->p[o->n++] = (uint8_t)b;
    else
        o->over = 1;
}

static void put_bits(struct out *o, unsigned code, int size)
{
    o->acc = (o->acc << size) | (code & ((1u << size) - 1));
    o->bits += size;
    while (o->bits >= 8) {
        unsigned b = (o->acc >> (o->bits - 8)) & 255;
        put_byte(o, b);
        if (b == 255)
            put_byte(o, 0);
        o->bits -= 8;
    }
}

static void put_word(struct out *o, unsigned v)
{
    put_byte(o, v >> 8);
    put_byte(o, v & 255);
}

static int bit_length(int v)
{
    int n = 0;
    while (v) {
        n++;
        v >>= 1;
    }
    return n;
}

/* One 8-point DCT (the matrix cosm applied to in[0], in[is], ...), by folding: the even outputs only need the sums
 * of mirrored inputs and the odd ones the differences, and the even half folds once more. 22 multiplications
 * where the plain product takes 64. */
static inline void dct8(const float *in, int is, float *out, int os)
{
    float a0 = in[0], a1 = in[is], a2 = in[2 * is], a3 = in[3 * is], a4 = in[4 * is], a5 = in[5 * is], a6 = in[6 * is], a7 = in[7 * is];
    float e0 = a0 + a7, e1 = a1 + a6, e2 = a2 + a5, e3 = a3 + a4;
    float o0 = a0 - a7, o1 = a1 - a6, o2 = a2 - a5, o3 = a3 - a4;
    float ee0 = e0 + e3, ee1 = e1 + e2, eo0 = e0 - e3, eo1 = e1 - e2;
    out[0] = cosm[0][0] * (ee0 + ee1);
    out[4 * os] = cosm[4][0] * (ee0 - ee1);
    out[2 * os] = cosm[2][0] * eo0 + cosm[2][1] * eo1;
    out[6 * os] = cosm[6][0] * eo0 + cosm[6][1] * eo1;
    out[os] = cosm[1][0] * o0 + cosm[1][1] * o1 + cosm[1][2] * o2 + cosm[1][3] * o3;
    out[3 * os] = cosm[3][0] * o0 + cosm[3][1] * o1 + cosm[3][2] * o2 + cosm[3][3] * o3;
    out[5 * os] = cosm[5][0] * o0 + cosm[5][1] * o1 + cosm[5][2] * o2 + cosm[5][3] * o3;
    out[7 * os] = cosm[7][0] * o0 + cosm[7][1] * o1 + cosm[7][2] * o2 + cosm[7][3] * o3;
}

/* One 8x8 block (levels already minus 128, in blk) into the stream. */
static int block_out(struct out *o, float *blk, const float *rq, const struct huff *dc, const struct huff *ac, int prev)
{
    float tmp[64], res[64];
    int q[64];
    for (int y = 0; y < 8; y++)                  /* rows: tmp = blk * C^T */
        dct8(blk + y * 8, 1, tmp + y * 8, 1);
    for (int u = 0; u < 8; u++)                  /* columns: res = C * tmp */
        dct8(tmp + u, 8, res + u, 8);
    for (int i = 0; i < 64; i++) {
        float f = res[i] * rq[i];
        q[i] = (int)(f < 0 ? f - 0.5f : f + 0.5f);
    }
    int diff = q[0] - prev;
    int a = diff < 0 ? -diff : diff, n = bit_length(a);
    put_bits(o, dc->code[n], dc->size[n]);
    if (n)
        put_bits(o, (unsigned)(diff < 0 ? diff - 1 : diff), n);
    int run = 0;
    for (int k = 1; k < 64; k++) {
        int v = q[zigzag[k]];
        if (!v) {
            run++;
            continue;
        }
        while (run > 15) {
            put_bits(o, ac->code[0xf0], ac->size[0xf0]);
            run -= 16;
        }
        int m = v < 0 ? -v : v, s = bit_length(m), sym = (run << 4) | s;
        put_bits(o, ac->code[sym], ac->size[sym]);
        put_bits(o, (unsigned)(v < 0 ? v - 1 : v), s);
        run = 0;
    }
    if (run)
        put_bits(o, ac->code[0], ac->size[0]);   /* end of block */
    return q[0];
}

static void put_table(struct out *o, int id, const uint8_t *q)
{
    put_word(o, 0xffdb);
    put_word(o, 67);
    put_byte(o, id);
    for (int k = 0; k < 64; k++)
        put_byte(o, q[zigzag[k]]);
}

static void put_huff(struct out *o, int cls_id, const uint8_t *bits, const uint8_t *vals, int n)
{
    put_word(o, 0xffc4);
    put_word(o, 19 + n);
    put_byte(o, cls_id);
    for (int i = 0; i < 16; i++)
        put_byte(o, bits[i]);
    for (int i = 0; i < n; i++)
        put_byte(o, vals[i]);
}

size_t mjpeg_encode(const uint32_t *rgb, int w, int h, int stride, int quality, uint8_t *buf, size_t cap)
{
    struct out o = { buf, 0, cap, 0, 0, 0 };
    if (quality < 1)
        quality = 1;
    if (quality > 100)
        quality = 100;
    tables(quality);
    put_word(&o, 0xffd8);
    put_table(&o, 0, q_l);
    put_table(&o, 1, q_c);
    put_word(&o, 0xffc0);                        /* baseline, 3 components, Y at 2x2 */
    put_word(&o, 17);
    put_byte(&o, 8);
    put_word(&o, (unsigned)h);
    put_word(&o, (unsigned)w);
    put_byte(&o, 3);
    put_byte(&o, 1); put_byte(&o, 0x22); put_byte(&o, 0);
    put_byte(&o, 2); put_byte(&o, 0x11); put_byte(&o, 1);
    put_byte(&o, 3); put_byte(&o, 0x11); put_byte(&o, 1);
    put_huff(&o, 0x00, dc_luma_bits, dc_vals, 12);
    put_huff(&o, 0x10, ac_luma_bits, ac_luma_vals, 162);
    put_huff(&o, 0x01, dc_chroma_bits, dc_vals, 12);
    put_huff(&o, 0x11, ac_chroma_bits, ac_chroma_vals, 162);
    put_word(&o, 0xffda);
    put_word(&o, 12);
    put_byte(&o, 3);
    put_byte(&o, 1); put_byte(&o, 0x00);
    put_byte(&o, 2); put_byte(&o, 0x11);
    put_byte(&o, 3); put_byte(&o, 0x11);
    put_byte(&o, 0); put_byte(&o, 63); put_byte(&o, 0);
    int pdy = 0, pdb = 0, pdr = 0;
    for (int my = 0; my < h; my += 16)
        for (int mx = 0; mx < w; mx += 16) {
            float yb[4][64], cb[64], cr[64];
            float cbs[64] = { 0 }, crs[64] = { 0 };
            for (int y = 0; y < 16; y++) {
                int sy = my + y < h ? my + y : h - 1;
                const uint32_t *row = rgb + (size_t)sy * (size_t)stride;
                for (int x = 0; x < 16; x++) {
                    int sx = mx + x < w ? mx + x : w - 1;
                    uint32_t px = row[sx];
                    int r = (int)(px >> 16) & 255, g = (int)(px >> 8) & 255, b = (int)px & 255;
                    float yy = 0.299f * r + 0.587f * g + 0.114f * b;
                    yb[(y >> 3) * 2 + (x >> 3)][(y & 7) * 8 + (x & 7)] = yy - 128.0f;
                    cbs[(y >> 1) * 8 + (x >> 1)] += -0.168736f * r - 0.331264f * g + 0.5f * b;
                    crs[(y >> 1) * 8 + (x >> 1)] += 0.5f * r - 0.418688f * g - 0.081312f * b;
                }
            }
            for (int i = 0; i < 64; i++) {
                cb[i] = cbs[i] * 0.25f;          /* the 2x2's average; the +128 and the -128 cancel */
                cr[i] = crs[i] * 0.25f;
            }
            for (int k = 0; k < 4; k++)
                pdy = block_out(&o, yb[k], rq_l, &dc_l, &ac_l, pdy);
            pdb = block_out(&o, cb, rq_c, &dc_c, &ac_c, pdb);
            pdr = block_out(&o, cr, rq_c, &dc_c, &ac_c, pdr);
        }
    if (o.bits)
        put_bits(&o, 0x7f, 8 - o.bits);          /* pad with ones */
    put_word(&o, 0xffd9);
    return o.over ? 0 : o.n;
}

/* --- the AVI ------------------------------------------------------------------------------- */

struct idx {
    uint32_t id, flags, off, size;
};

struct avi {
    uint8_t *buf;
    size_t len, cap, max;
    struct idx *idx;
    int nidx, idx_cap;
    int w, h, rate;
    int frames;
    uint32_t samples;
    size_t movi_at;                              /* where the 'movi' list's data starts */
};

#define FOURCC(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | (uint32_t)(c) << 16 | (uint32_t)(d) << 24)
#define HEADER_LEN 4096                          /* room for all the headers (a JUNK chunk fills what's unused) */

static void le16(uint8_t *p, unsigned v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void le32(uint8_t *p, uint32_t v)
{
    le16(p, v & 0xffff);
    le16(p + 2, v >> 16);
}

static int room(struct avi *a, size_t more)
{
    if (a->len + more > a->max)
        return -1;
    if (a->len + more > a->cap) {
        size_t nc = a->cap ? a->cap : 1u << 20;
        while (nc < a->len + more)
            nc *= 2;
        if (nc > a->max)
            nc = a->max;
        uint8_t *nb = realloc(a->buf, nc);
        if (!nb)
            return -1;
        a->buf = nb;
        a->cap = nc;
    }
    return 0;
}

struct avi *avi_begin(int w, int h, int audio_rate, size_t max_bytes)
{
    struct avi *a = calloc(1, sizeof(*a));
    if (!a)
        return 0;
    a->w = w;
    a->h = h;
    a->rate = audio_rate;
    a->max = max_bytes;
    if (room(a, HEADER_LEN)) {
        free(a);
        return 0;
    }
    memset(a->buf, 0, HEADER_LEN);
    a->len = HEADER_LEN;
    a->movi_at = HEADER_LEN + 12;                /* LIST, size, 'movi' */
    a->len = a->movi_at;
    return a;
}

static int chunk(struct avi *a, uint32_t id, const void *data, size_t n, uint32_t flags)
{
    size_t padded = (n + 1) & ~(size_t)1;
    if (room(a, 8 + padded + sizeof(struct idx) * (size_t)(a->nidx + 4)))
        return -1;
    if (a->nidx == a->idx_cap) {
        int nc = a->idx_cap ? a->idx_cap * 2 : 256;
        struct idx *ni = realloc(a->idx, sizeof(*ni) * (size_t)nc);
        if (!ni)
            return -1;
        a->idx = ni;
        a->idx_cap = nc;
    }
    a->idx[a->nidx++] = (struct idx){ id, flags, (uint32_t)(a->len - (a->movi_at - 4)), (uint32_t)n };
    le32(a->buf + a->len, id);
    le32(a->buf + a->len + 4, (uint32_t)n);
    memcpy(a->buf + a->len + 8, data, n);
    if (padded != n)
        a->buf[a->len + 8 + n] = 0;
    a->len += 8 + padded;
    return 0;
}

int avi_add_audio(struct avi *a, const int16_t *pcm, int samples)
{
    if (!a->rate || samples <= 0)
        return 0;
    uint8_t *tmp = malloc((size_t)samples * 2);
    if (!tmp)
        return -1;
    for (int i = 0; i < samples; i++)
        le16(tmp + 2 * i, (uint16_t)pcm[i]);
    int err = chunk(a, FOURCC('0', '1', 'w', 'b'), tmp, (size_t)samples * 2, 0x10);
    free(tmp);
    if (!err)
        a->samples += (uint32_t)samples;
    return err;
}

int avi_add_video(struct avi *a, const uint8_t *jpeg, size_t len)
{
    if (chunk(a, FOURCC('0', '0', 'd', 'c'), jpeg, len, 0x10))
        return -1;
    a->frames++;
    return 0;
}

int avi_frames(const struct avi *a)
{
    return a->frames;
}

size_t avi_size(const struct avi *a)
{
    return a->len;
}

void avi_abort(struct avi *a)
{
    if (!a)
        return;
    free(a->buf);
    free(a->idx);
    free(a);
}

/* The headers, into the room kept at the front. */
static void headers(struct avi *a, uint32_t ms)
{
    uint8_t *p = a->buf;
    uint32_t fps1000 = ms ? (uint32_t)((uint64_t)a->frames * 1000000u / ms) : 15000;
    if (fps1000 < 1000)
        fps1000 = 1000;
    uint32_t usec = (uint32_t)(1000000000ull / fps1000);
    int audio = a->rate != 0;
    size_t hdrl_len = 4 + 8 + 56 + (12 + 8 + 56 + 8 + 40) + (audio ? 12 + 8 + 56 + 8 + 16 : 0);
    size_t o = 0;
    le32(p + o, FOURCC('R', 'I', 'F', 'F')); le32(p + o + 4, (uint32_t)(a->len - 8 + 8 + (size_t)a->nidx * 16));
    le32(p + o + 8, FOURCC('A', 'V', 'I', ' '));
    o = 12;
    le32(p + o, FOURCC('L', 'I', 'S', 'T')); le32(p + o + 4, (uint32_t)hdrl_len); le32(p + o + 8, FOURCC('h', 'd', 'r', 'l'));
    o += 12;
    le32(p + o, FOURCC('a', 'v', 'i', 'h')); le32(p + o + 4, 56);
    uint8_t *m = p + o + 8;
    le32(m, usec);
    le32(m + 4, 0);
    le32(m + 8, 0);
    le32(m + 12, 0x10);                          /* has an index */
    le32(m + 16, (uint32_t)a->frames);
    le32(m + 20, 0);
    le32(m + 24, audio ? 2 : 1);
    le32(m + 28, 1 << 20);
    le32(m + 32, (uint32_t)a->w);
    le32(m + 36, (uint32_t)a->h);
    o += 8 + 56;
    /* the video stream */
    le32(p + o, FOURCC('L', 'I', 'S', 'T')); le32(p + o + 4, 4 + 8 + 56 + 8 + 40); le32(p + o + 8, FOURCC('s', 't', 'r', 'l'));
    o += 12;
    le32(p + o, FOURCC('s', 't', 'r', 'h')); le32(p + o + 4, 56);
    m = p + o + 8;
    le32(m, FOURCC('v', 'i', 'd', 's'));
    le32(m + 4, FOURCC('M', 'J', 'P', 'G'));
    le32(m + 20, 1000);                          /* scale */
    le32(m + 24, fps1000);                       /* rate */
    le32(m + 32, (uint32_t)a->frames);
    le32(m + 36, 1 << 20);
    le32(m + 40, 0xffffffffu);
    le16(m + 52, (unsigned)a->w);                /* the frame rectangle's right and bottom */
    le16(m + 54, (unsigned)a->h);
    o += 8 + 56;
    le32(p + o, FOURCC('s', 't', 'r', 'f')); le32(p + o + 4, 40);
    m = p + o + 8;
    le32(m, 40);
    le32(m + 4, (uint32_t)a->w);
    le32(m + 8, (uint32_t)a->h);
    le16(m + 12, 1);
    le16(m + 14, 24);
    le32(m + 16, FOURCC('M', 'J', 'P', 'G'));
    le32(m + 20, (uint32_t)a->w * (uint32_t)a->h * 3);
    o += 8 + 40;
    if (audio) {
        le32(p + o, FOURCC('L', 'I', 'S', 'T')); le32(p + o + 4, 4 + 8 + 56 + 8 + 16); le32(p + o + 8, FOURCC('s', 't', 'r', 'l'));
        o += 12;
        le32(p + o, FOURCC('s', 't', 'r', 'h')); le32(p + o + 4, 56);
        m = p + o + 8;
        le32(m, FOURCC('a', 'u', 'd', 's'));
        le32(m + 20, 1);
        le32(m + 24, (uint32_t)a->rate);
        le32(m + 32, a->samples);
        le32(m + 36, 1 << 16);
        le32(m + 40, 0xffffffffu);
        le32(m + 44, 2);                         /* sample size */
        o += 8 + 56;
        le32(p + o, FOURCC('s', 't', 'r', 'f')); le32(p + o + 4, 16);
        m = p + o + 8;
        le16(m, 1);                              /* PCM */
        le16(m + 2, 1);                          /* mono */
        le32(m + 4, (uint32_t)a->rate);
        le32(m + 8, (uint32_t)a->rate * 2);
        le16(m + 12, 2);
        le16(m + 14, 16);
        o += 8 + 16;
    }
    /* a JUNK chunk takes up the rest, so 'movi' starts where it was promised */
    size_t junk = HEADER_LEN - o - 8;
    le32(p + o, FOURCC('J', 'U', 'N', 'K')); le32(p + o + 4, (uint32_t)junk);
    memset(p + o + 8, 0, junk);
    le32(p + HEADER_LEN, FOURCC('L', 'I', 'S', 'T'));
    le32(p + HEADER_LEN + 4, (uint32_t)(a->len - HEADER_LEN - 8));
    le32(p + HEADER_LEN + 8, FOURCC('m', 'o', 'v', 'i'));
}

uint8_t *avi_finish(struct avi *a, uint32_t ms, size_t *len)
{
    if (a->frames < 1 || room(a, 8 + (size_t)a->nidx * 16 + 16)) {
        avi_abort(a);
        return 0;
    }
    size_t movi_end = a->len;
    le32(a->buf + a->len, FOURCC('i', 'd', 'x', '1'));
    le32(a->buf + a->len + 4, (uint32_t)a->nidx * 16);
    a->len += 8;
    for (int i = 0; i < a->nidx; i++) {
        le32(a->buf + a->len, a->idx[i].id);
        le32(a->buf + a->len + 4, a->idx[i].flags);
        le32(a->buf + a->len + 8, a->idx[i].off);
        le32(a->buf + a->len + 12, a->idx[i].size);
        a->len += 16;
    }
    size_t total = a->len;
    a->len = movi_end;                           /* the movi list ends before the index */
    headers(a, ms);
    le32(a->buf + 4, (uint32_t)(total - 8));     /* the RIFF's size covers the index too */
    uint8_t *out = a->buf;
    *len = total;
    free(a->idx);
    free(a);
    return out;
}

/* How fast this machine shows the welcome film: each picture decoded with Go's own decoder (apps/files/image.c)
 * and scaled to fill 720x1280 the way platform/film.c does it (gfx_blit_scaled). Nothing is drawn or written.
 * Built by tools/film/filmbench.sh for the phone (or the PC); run: filmbench FILM.avi */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "apps/files/image.h"
#include "kernel/font.h"
#include "kernel/gfx.h"

const uint8_t *font_glyph(uint8_t c)    /* gfx.c's text, never used here */
{
    (void)c;
    return 0;
}

#define ARENA_BYTES (12u << 20)
static uint8_t *arena;
static uint32_t used;

static void *arena_alloc(uint32_t n)
{
    uint32_t at = (used + 15) & ~15u;
    if (n > ARENA_BYTES || at > ARENA_BYTES - n)
        return 0;
    used = at + n;
    memset(arena + at, 0, n);
    return arena + at;
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

int main(int argc, char **argv)
{
    if (argc < 2)
        return fprintf(stderr, "usage: filmbench FILM.avi\n"), 2;
    FILE *f = fopen(argv[1], "rb");
    if (!f)
        return perror(argv[1]), 1;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *file = malloc((size_t)n);
    arena = malloc(ARENA_BYTES);
    if (!file || !arena || fread(file, 1, (size_t)n, f) != (size_t)n)
        return fprintf(stderr, "can't read it\n"), 1;
    fclose(f);
    uint32_t *screen = malloc(720 * 1280 * 4);
    struct gfx_surface s = { screen, 720, 1280, 720 };
    int frames = 0, w = 0, h = 0;
    double dec = 0, blit = 0, worst = 0;
    for (uint32_t o = 12; o + 8 <= (uint32_t)n;) {
        const uint8_t *id = file + o;
        uint32_t sz = rd32(id + 4);
        if (!memcmp(id, "LIST", 4)) {
            o += 12;
            continue;
        }
        if (!memcmp(id, "00dc", 4)) {
            struct image im;
            const char *why = 0;
            used = 0;
            double t0 = now();
            if (image_decode(id + 8, sz, arena_alloc, &im, &why))
                return fprintf(stderr, "picture %d: %s\n", frames, why ? why : "can't decode"), 1;
            double t1 = now();
            int dw = s.w, dh = (int)((int64_t)s.w * im.h / im.w);
            if (dh < s.h)
                dh = s.h, dw = (int)((int64_t)s.h * im.w / im.h);
            struct gfx_surface src = { im.px, im.w, im.h, im.w };
            gfx_blit_scaled(&s, (struct gfx_rect){ (s.w - dw) / 2, (s.h - dh) / 2, dw, dh }, &src,
                            (struct gfx_rect){ 0, 0, im.w, im.h }, 255, 0);
            double t2 = now();
            dec += t1 - t0;
            blit += t2 - t1;
            if (t2 - t0 > worst)
                worst = t2 - t0;
            w = im.w, h = im.h;
            frames++;
        }
        o += 8 + sz + (sz & 1);
    }
    if (!frames)
        return fprintf(stderr, "no pictures\n"), 1;
    double each = (dec + blit) / frames;
    printf("%s: %d pictures %dx%d; decode %.1f ms, scale %.1f ms, together %.1f ms (worst %.1f): %.1f a second\n",
           argv[1], frames, w, h, dec / frames * 1000, blit / frames * 1000, each * 1000, worst * 1000, 1 / each);
    return 0;
}

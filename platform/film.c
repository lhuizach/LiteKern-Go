/* LiteKern Go: the welcome film's player (kernel/film.h). The file is read whole; the picture follows the
 * clock, so a slow phone skips pictures rather than falling behind the sound. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps/files/image.h"
#include "kernel/film.h"
#include "kernel/printk.h"
#include "kernel/screen.h"
#include "kernel/timing.h"
#include "sdk/audio.h"

#define FILE_MAX (48u << 20)
#define ARENA_BYTES (12u << 20)         /* what decoding a picture may use */
#define OUT_RATE 48000

static struct {
    uint8_t *file, *arena;
    uint32_t len, used;
    struct { uint32_t off, len; } *frame;
    int nframes, shown_at, shown;
    int16_t *sound;
    uint32_t nsound, rate, at, step, fps_n, fps_d;
    uint32_t start;                     /* 0: not started */
    int audio, tries;
} fm;

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void *arena_alloc(uint32_t n)
{
    uint32_t at = (fm.used + 15) & ~15u;
    if (n > ARENA_BYTES || at > ARENA_BYTES - n)
        return 0;
    fm.used = at + n;
    memset(fm.arena + at, 0, n);
    return fm.arena + at;
}

void film_close(void)
{
    if (fm.audio)
        k86_audio_close();
    free(fm.file);
    free(fm.arena);
    free(fm.frame);
    free(fm.sound);
    memset(&fm, 0, sizeof(fm));
}

/* The chunks of the AVI: the rates ('strh'), the pictures ('00dc') and the sound ('01wb'). */
static int parse(void)
{
    int cap = 0, is_sound = 0;
    uint32_t room = fm.len / 2;
    if (fm.len < 16 || memcmp(fm.file, "RIFF", 4) || memcmp(fm.file + 8, "AVI ", 4))
        return -1;
    fm.fps_n = 15;
    fm.fps_d = 1;
    fm.sound = malloc((size_t)room * 2 + 2);
    if (!fm.sound)
        return -1;
    for (uint32_t o = 12; o + 8 <= fm.len;) {
        const uint8_t *id = fm.file + o;
        uint32_t sz = rd32(id + 4);
        if (!memcmp(id, "LIST", 4)) {
            o += 12;
            continue;
        }
        if (sz > fm.len - o - 8)
            break;
        if (!memcmp(id, "strh", 4) && sz >= 36) {
            const uint8_t *s = id + 8;
            is_sound = !memcmp(s, "auds", 4);
            uint32_t scale = rd32(s + 20), rate = rd32(s + 24);
            if (is_sound && scale == 1)
                fm.rate = rate;
            else if (!is_sound && scale && rate)
                fm.fps_n = rate, fm.fps_d = scale;
        } else if (!memcmp(id, "00dc", 4)) {
            if (fm.nframes == cap) {
                cap = cap ? cap * 2 : 512;
                void *p = realloc(fm.frame, sizeof(*fm.frame) * (size_t)cap);
                if (!p)
                    return -1;
                fm.frame = p;
            }
            fm.frame[fm.nframes].off = o + 8;
            fm.frame[fm.nframes++].len = sz;
        } else if (!memcmp(id, "01wb", 4) && fm.nsound + sz / 2 <= room) {
            memcpy(fm.sound + fm.nsound, id + 8, sz & ~1u);
            fm.nsound += sz / 2;
        }
        o += 8 + sz + (sz & 1);
    }
    if (!fm.rate || fm.rate > OUT_RATE)
        fm.nsound = 0;
    return fm.nframes ? 0 : -1;
}

int film_open(void)
{
    const char *path = getenv("LKX_FILM");
    if (!path)
        path = "/extras/lkx-film.avi";
    film_close();
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    long n = fseek(f, 0, SEEK_END) ? -1 : ftell(f);
    if (n > 64 && n <= (long)FILE_MAX && !fseek(f, 0, SEEK_SET)) {
        fm.file = malloc((size_t)n);
        fm.arena = malloc(ARENA_BYTES);
        if (fm.file && fm.arena && fread(fm.file, 1, (size_t)n, f) == (size_t)n)
            fm.len = (uint32_t)n;
    }
    fclose(f);
    if (!fm.len || parse()) {
        kprintf("film: %s can't be played\n", path);
        film_close();
        return -1;
    }
    fm.shown_at = -1;
    kprintf("film: %d pictures, %u a second\n", fm.nframes, (unsigned)(fm.fps_n / fm.fps_d));
    return 0;
}

/* Hand the speaker what it has room for. */
static void feed(void)
{
    int16_t buf[1536 * 2];
    if (!fm.nsound)
        return;
    if (!fm.audio) {                    /* a tap's sound may still hold the speaker: try for a while */
        if (fm.tries++ > 100 || k86_audio_open(OUT_RATE))
            return;
        fm.audio = 1;
        fm.at = (uint32_t)((uint64_t)(uptime_ms() - fm.start) * fm.rate / 1000);
    }
    while (fm.at < fm.nsound) {
        int room = k86_audio_space(), n = 0;
        if (room < 96)
            break;
        int want = room < 1536 ? room : 1536;
        for (; n < want && fm.at < fm.nsound; n++) {
            buf[2 * n] = buf[2 * n + 1] = fm.sound[fm.at];
            for (fm.step += fm.rate; fm.step >= OUT_RATE; fm.step -= OUT_RATE)
                fm.at++;
        }
        if (k86_audio_write(buf, n) < n)
            break;
    }
    k86_audio_start();
}

int film_tick(struct gfx_surface *s)
{
    if (!fm.len)
        return 0;
    if (!fm.start)
        fm.start = uptime_ms() ? uptime_ms() : 1;
    int i = (int)((uint64_t)(uptime_ms() - fm.start) * fm.fps_n / fm.fps_d / 1000);
    if (i >= fm.nframes) {
        kprintf("film: showed %d of %d pictures in %u ms\n", fm.shown, fm.nframes, (unsigned)(uptime_ms() - fm.start));
        film_close();
        return 0;
    }
    feed();
    if (i == fm.shown_at)
        return 1;
    struct image im;
    const char *why = 0;
    fm.used = 0;
    fm.shown_at = i;
    if (image_decode(fm.file + fm.frame[i].off, fm.frame[i].len, arena_alloc, &im, &why) || im.w < 1 || im.h < 1)
        return 1;                       /* a bad picture: the last one stays */
    /* to fill the screen, its middle kept */
    int dw = s->w, dh = (int)((int64_t)s->w * im.h / im.w);
    if (dh < s->h)
        dh = s->h, dw = (int)((int64_t)s->h * im.w / im.h);
    struct gfx_surface src = { im.px, im.w, im.h, im.w };
    gfx_blit_scaled(s, (struct gfx_rect){ (s->w - dw) / 2, (s->h - dh) / 2, dw, dh }, &src,
                    (struct gfx_rect){ 0, 0, im.w, im.h }, 255, 0);
    screen_damage_all();
    screen_present();
    fm.shown++;
    return 1;
}

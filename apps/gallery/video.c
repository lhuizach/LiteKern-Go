/* Gallery: playing the videos Camera records (see video.h). */
#include "video.h"
#include "apps/files/image.h"
#include "kernel/text.h"
#include "kernel/theme.h"
#include "sdk/audio.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FILE_MAX (64u << 20)
#define ARENA_BYTES (12u << 20)         /* what decoding a picture may use; reset for every picture */
#define OUT_RATE 48000
#define BAR_H 12
#define BAR_PAD 36

struct span {
    uint32_t off, len;
};

static uint8_t *file;
static uint32_t flen;
static struct span *frames;
static int nframes, fcap;
static int16_t *aud;                    /* all the sound, 16 bit mono */
static uint32_t naud;
static uint32_t arate;
static uint64_t rate_n = 15000, rate_d = 1000;      /* frames a second = rate_n / rate_d */
static int open_ok;

static uint8_t *arena;
static uint32_t arena_used;
static struct image cur;                /* the picture on screen */
static int cur_idx = -1;

static int playing;
static uint32_t t_start;                /* uptime when the clock was 0 (while playing) */
static uint32_t t_pos;                  /* the clock, ms, while paused */
static uint32_t apos, astep;            /* sound samples (at arate) handed to the speaker, and the stepping between them */
static int audio_on;
static int held;                    /* the speaker stream is open but idle (a pause by the user) */
static int redraw;

static int ends_with(const char *n, const char *ext)
{
    size_t a = strlen(n), b = strlen(ext);
    if (a < b)
        return 0;
    for (size_t i = 0; i < b; i++) {
        char c = n[a - b + i];
        if (c >= 'A' && c <= 'Z')
            c = (char)(c + 32);
        if (c != ext[i])
            return 0;
    }
    return 1;
}

int video_named(const char *name)
{
    return ends_with(name, ".avi");
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void *arena_alloc(uint32_t n)
{
    uint32_t at = (arena_used + 15) & ~15u;
    if (!arena || n > ARENA_BYTES || at > ARENA_BYTES - n)
        return 0;
    arena_used = at + n;
    memset(arena + at, 0, n);
    return arena + at;
}

static void release(void)
{
    if (audio_on || held) {
        k86_audio_close();
        audio_on = held = 0;
    }
    free(file);
    free(frames);
    free(aud);
    file = 0;
    frames = 0;
    aud = 0;
    nframes = fcap = 0;
    naud = 0;
    flen = 0;
    cur_idx = -1;
    cur.px = 0;
    playing = 0;
    open_ok = 0;
}

static int read_all(int vol, const char *dir, const struct k86_dirent *e, const char **why)
{
    if (e->size > FILE_MAX || e->size < 64) {
        *why = "Videos up to 64 MB can be played.";
        return -1;
    }
    file = malloc(e->size);
    if (!file) {
        *why = "There isn't enough memory to play it.";
        return -1;
    }
    int n = k86_read(vol, dir, e->name, file, e->size);
    if (n < 64) {
        *why = "The file couldn't be read.";
        return -1;
    }
    flen = (uint32_t)n;
    return 0;
}

/* Walk the file: the chunks of 'movi' are the pictures and the sound; 'strh' says the rates. */
static int parse(const char **why)
{
    uint32_t o = 12;
    int in_audio = 0;
    uint32_t asamples = 0;
    if (flen < 16 || memcmp(file, "RIFF", 4) || memcmp(file + 8, "AVI ", 4)) {
        *why = "This isn't a video the phone can play.";
        return -1;
    }
    /* first pass: how much sound there is */
    for (uint32_t q = 12; q + 8 <= flen;) {
        uint32_t sz = rd32(file + q + 4);
        if (!memcmp(file + q, "LIST", 4)) {
            q += 12;
            continue;
        }
        if (!memcmp(file + q, "01wb", 4) && q + 8 + sz <= flen)
            asamples += sz / 2;
        q += 8 + sz + (sz & 1);
    }
    aud = malloc((size_t)(asamples ? asamples : 1) * 2);
    if (!aud) {
        *why = "There isn't enough memory to play it.";
        return -1;
    }
    while (o + 8 <= flen) {
        uint32_t sz = rd32(file + o + 4);
        const uint8_t *id = file + o;
        if (!memcmp(id, "LIST", 4)) {
            o += 12;
            continue;
        }
        if (o + 8 + sz > flen)
            break;                                  /* cut short: play what there is */
        if (!memcmp(id, "strh", 4) && sz >= 36) {
            const uint8_t *s = file + o + 8;
            in_audio = !memcmp(s, "auds", 4);
            uint32_t scale = rd32(s + 20), rate = rd32(s + 24);
            if (in_audio) {
                if (scale == 1)
                    arate = rate;
            } else if (scale && rate) {
                rate_n = rate;
                rate_d = scale;
            }
        } else if (!memcmp(id, "00dc", 4)) {
            if (nframes == fcap) {
                int nc = fcap ? fcap * 2 : 512;
                struct span *nf = realloc(frames, sizeof(*nf) * (size_t)nc);
                if (!nf) {
                    *why = "There isn't enough memory to play it.";
                    return -1;
                }
                frames = nf;
                fcap = nc;
            }
            frames[nframes++] = (struct span){ o + 8, sz };
        } else if (!memcmp(id, "01wb", 4) && naud + sz / 2 <= asamples) {
            memcpy(aud + naud, file + o + 8, sz & ~1u);
            naud += sz / 2;
        }
        o += 8 + sz + (sz & 1);
    }
    if (!nframes) {
        *why = "There's no picture in this video.";
        return -1;
    }
    if (!arate)
        naud = 0;
    return 0;
}

static uint32_t shown_n, shown_from;            /* how playback kept up, for the log */

static int decode(int i, const char **why)
{
    if (!arena) {
        arena = malloc(ARENA_BYTES);
        if (!arena) {
            *why = "There isn't enough memory to play it.";
            return -1;
        }
    }
    arena_used = 0;
    cur.px = 0;
    cur_idx = -1;
    if (image_decode(file + frames[i].off, frames[i].len, arena_alloc, &cur, why)) {
        cur.px = 0;
        return -1;
    }
    cur_idx = i;
    return 0;
}

int video_thumb(int vol, const char *dir, const struct k86_dirent *e, uint32_t *out, int size)
{
    const char *why = 0;
    int ok = 0;
    if (open_ok)
        return -1;
    if (!read_all(vol, dir, e, &why) && !parse(&why) && !decode(0, &why)) {
        int side = cur.w < cur.h ? cur.w : cur.h, ox = (cur.w - side) / 2, oy = (cur.h - side) / 2;
        for (int y = 0; y < size; y++)
            for (int x = 0; x < size; x++)
                out[y * size + x] = cur.px[(size_t)(oy + y * side / size) * (size_t)cur.w + (size_t)(ox + x * side / size)] & 0xffffff;
        ok = 1;
    }
    release();
    return ok ? 0 : -1;
}

int video_open(int vol, const char *dir, const struct k86_dirent *e, const char **why)
{
    release();
    if (read_all(vol, dir, e, why) || parse(why) || decode(0, why)) {
        release();
        return -1;
    }
    open_ok = 1;
    t_pos = 0;
    redraw = 1;
    k86_logf("gallery: video %s %dx%d, %d pictures, sound %s", e->name, cur.w, cur.h, (uint32_t)nframes, naud ? "yes" : "no");
    return 0;
}

void video_close(void)
{
    release();
}

static uint32_t duration_ms(void)
{
    return (uint32_t)((uint64_t)nframes * 1000 * rate_d / rate_n);
}

static uint32_t clock_ms(void)
{
    return playing ? k86_uptime_ms() - t_start : t_pos;
}

int video_playing(void)
{
    return open_ok && playing;
}

static void audio_start(uint32_t at_ms)
{
    if (!naud)
        return;
    if (held) {                                     /* still open from the pause: clear what is queued, no reopening */
        k86_audio_flush();
        audio_on = 1;
        held = 0;
        apos = (uint32_t)((uint64_t)at_ms * arate / 1000);
        astep = 0;
    } else if (k86_audio_open(OUT_RATE) == 0) {
        audio_on = 1;
        apos = (uint32_t)((uint64_t)at_ms * arate / 1000);
        astep = 0;
    }
}

/* keep: a pause by the user keeps the speaker stream open and silent, so playing again needs no reopening (the
 * reopening is what let old sound out); anything else lets the speaker go. */
static void pause_audio(int keep)
{
    if (!audio_on)
        return;
    static const int16_t zeros[1024 * 2];
    k86_audio_flush();
    if (keep) {                                     /* silence in the ring, then it runs dry by itself */
        for (int left = k86_audio_buffer(), tries = 0; left > 0 && tries < 64; tries++) {
            int n = left < 1024 ? left : 1024, w = k86_audio_write(zeros, n);
            if (w <= 0)
                break;
            left -= w;
        }
        k86_audio_start();
        held = 1;
    } else {
        k86_audio_close();                          /* the only way to silence it */
    }
    audio_on = 0;
}

static void pause_with(int keep)
{
    if (!open_ok || !playing)
        return;
    t_pos = clock_ms();
    playing = 0;
    pause_audio(keep);
    redraw = 1;
}

void video_pause(void)
{
    if (held) {                                     /* the speaker is wanted elsewhere: let it go */
        k86_audio_close();
        held = 0;
    }
    pause_with(0);
}

void video_toggle(void)
{
    if (!open_ok)
        return;
    if (playing) {
        pause_with(1);
        return;
    }
    if (t_pos >= duration_ms())
        t_pos = 0;
    int i = (int)((uint64_t)t_pos * rate_n / rate_d / 1000);
    if (i >= nframes)
        i = nframes - 1;
    if (i != cur_idx) {                             /* the first picture before the sound: a slow decode after the sound */
        const char *why;                            /* has started lets the speaker run dry and loop what's left */
        decode(i, &why);
    }
    t_start = k86_uptime_ms() - t_pos;
    shown_n = 0;
    shown_from = t_pos;
    playing = 1;
    audio_start(t_pos);
    redraw = 1;
}

/* Hand the speaker what it has room for: each output frame takes the source sample under it (arate to OUT_RATE by
 * stepping), left and right the same. */
static void feed(void)
{
    int16_t buf[1536 * 2];
    while (audio_on && apos < naud) {
        int room = k86_audio_space();
        if (room < 96)
            break;
        int want = room < 1536 ? room : 1536, n = 0;
        for (; n < want && apos < naud; n++) {
            int v = aud[apos] * 2;                  /* clips from before the recording gain were very quiet */
            buf[2 * n] = buf[2 * n + 1] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
            astep += arate;
            if (astep >= OUT_RATE) {
                astep -= OUT_RATE;
                apos++;
            }
        }
        if (k86_audio_write(buf, n) < n)
            break;
    }
    /* Start only with a good part of the ring written (or the end of the sound written): started with a few frames
     * in, the speaker plays what was left in the ring from before the pause first (the same word over and over). */
    if (audio_on && (apos >= naud || k86_audio_buffer() - k86_audio_space() >= k86_audio_buffer() / 2))
        k86_audio_start();
}

int video_tick(void)
{
    int r = redraw;
    redraw = 0;
    if (!open_ok || !playing)
        return r;
    uint32_t t = clock_ms();
    if (t >= duration_ms()) {                       /* the end: back to the first picture, paused */
        k86_logf("gallery: showed %u of %u pictures in %u ms", shown_n,
                 (uint32_t)((uint64_t)(duration_ms() - shown_from) * rate_n / rate_d / 1000), duration_ms() - shown_from);
        video_pause();
        t_pos = 0;
        const char *why;
        decode(0, &why);
        return 1;
    }
    int i = (int)((uint64_t)t * rate_n / rate_d / 1000);
    if (i >= nframes)
        i = nframes - 1;
    feed();
    if (i != cur_idx) {
        const char *why;
        if (decode(i, &why)) {
            video_pause();
            return 1;
        }
        shown_n++;
        return 1;
    }
    return r;
}

static struct gfx_rect bar_rect(struct gfx_rect r)
{
    return (struct gfx_rect){ r.x + BAR_PAD, r.y + r.h - BAR_PAD - BAR_H, r.w - 2 * BAR_PAD, BAR_H };
}

void video_draw(struct gfx_surface *c, struct gfx_rect r)
{
    const struct theme *t = theme_get();
    gfx_fill_rect(c, r.x, r.y, r.w, r.h, t->window_bg);
    if (open_ok && cur.px && cur.w > 0 && cur.h > 0) {
        int dw = r.w, dh = r.w * cur.h / cur.w;
        if (dh > r.h) {
            dh = r.h;
            dw = r.h * cur.w / cur.h;
        }
        struct gfx_surface src = { cur.px, cur.w, cur.h, cur.w };
        gfx_blit_scaled(c, (struct gfx_rect){ r.x + (r.w - dw) / 2, r.y + (r.h - dh) / 2, dw, dh }, &src,
                        (struct gfx_rect){ 0, 0, cur.w, cur.h }, 255, 0);
    }
    if (open_ok) {
        if (!playing) {                             /* a round play button in the middle */
            int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
            gfx_fill_circle(c, cx, cy, 64, 0x202020);
            for (int y = -30; y <= 30; y++) {
                int w = 52 - (y < 0 ? -y : y) * 52 / 30;
                gfx_fill_rect(c, cx - 14, cy + y, w, 1, 0xffffff);
            }
        }
        struct gfx_rect b = bar_rect(r);
        uint32_t dur = duration_ms(), pos = clock_ms();
        if (pos > dur)
            pos = dur;
        int lh = text_height(TEXT_SMALL);
        gfx_fill_round_rect(c, b.x - 20, b.y - lh - 28, b.w + 40, lh + b.h + 48, 24, 0x202020);   /* a backing: the picture can be any colour */
        gfx_fill_round_rect(c, b.x, b.y, b.w, b.h, b.h / 2, 0x585858);
        int fill = dur ? (int)((uint64_t)pos * (uint32_t)b.w / dur) : 0;
        if (fill > 0)
            gfx_fill_round_rect(c, b.x, b.y, fill < b.h ? b.h : fill, b.h, b.h / 2, 0xffffff);
        char label[24];
        snprintf(label, sizeof(label), "%u:%02u / %u:%02u", pos / 60000, pos / 1000 % 60, dur / 60000, dur / 1000 % 60);
        text_draw(c, b.x, b.y - text_height(TEXT_SMALL) - 8, label, TEXT_SMALL, 0xffffff);
    }
    k86_present(r.x, r.y, r.w, r.h);
}

void video_tap(struct gfx_rect r, int x, int y)
{
    if (!open_ok)
        return;
    struct gfx_rect b = bar_rect(r);
    if (y >= b.y - 32 && y < b.y + b.h + 32 && x >= b.x - 16 && x < b.x + b.w + 16) {
        int fx = x < b.x ? 0 : x > b.x + b.w ? b.w : x - b.x;
        uint32_t to = (uint32_t)((uint64_t)fx * duration_ms() / (uint32_t)b.w);
        int was = playing;
        if (was)
            pause_with(1);
        t_pos = to;
        int i = (int)((uint64_t)to * rate_n / rate_d / 1000);
        const char *why;
        decode(i < nframes ? i : nframes - 1, &why);
        if (was)
            video_toggle();
        redraw = 1;
        return;
    }
    video_toggle();
}

int video_audio_held(void)
{
    return held;
}

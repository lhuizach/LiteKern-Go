/* LiteKern Go: the charging picture (kernel/chargeanim.h). Integers only. */
#include "kernel/chargeanim.h"
#include "kernel/screen.h"
#include "kernel/string.h"

#define SHOW_MS 3200            /* how long it stays */
#define FILL_MS 800             /* the ring filling up to the level */
#define FADE_MS 300             /* in and out */
#define FRAME_MS 33
#define TURN 1024               /* one whole turn, in this angle's units */
#define RADIUS 190
#define THICK 26
#define GREEN 0x57e389u

static int active, level;
static uint32_t t0, drawn;

void chargeanim_start(int percent, uint32_t now)
{
    level = percent < 0 ? 0 : percent > 100 ? 100 : percent;
    t0 = now;
    drawn = 0;
    active = 1;
}

void chargeanim_stop(void)
{
    active = 0;
}

int chargeanim_active(void)
{
    return active;
}

int chargeanim_tick(uint32_t now)
{
    if (!active)
        return 0;
    if (now - t0 >= SHOW_MS) {
        active = 0;
        return 1;
    }
    if (drawn && now - drawn < FRAME_MS)
        return 0;
    drawn = now | 1;
    return 1;
}

static int root(uint32_t v)
{
    uint32_t r = 0, bit = 1u << 30;
    while (bit > v)
        bit >>= 2;
    while (bit) {
        if (v >= r + bit) {
            v -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return (int)r;
}

/* The angle of (x, y), clockwise from 12 o'clock, 0..TURN-1. */
static int angle(int x, int y)
{
    int ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
    if (!ax && !ay)
        return 0;
    int a = ax >= ay ? ay * (TURN / 8) / ax : TURN / 4 - ax * (TURN / 8) / ay;
    if (x < 0)
        a = TURN / 2 - a;
    if (y < 0)
        a = TURN - a;
    return (a + TURN / 4) & (TURN - 1);
}

/* The ring: filled clockwise up to `upto` (in TURN units) in green, the rest faint. */
static void ring(struct gfx_surface *s, int cx, int cy, int upto, int fade)
{
    int mid = RADIUS * 16 - THICK * 8, half = THICK * 8;        /* in 1/16 px */
    for (int y = -RADIUS - 1; y <= RADIUS + 1; y++) {
        if (cy + y < 0 || cy + y >= s->h)
            continue;
        uint32_t *row = s->px + (cy + y) * s->stride;
        for (int x = -RADIUS - 1; x <= RADIUS + 1; x++) {
            if (cx + x < 0 || cx + x >= s->w)
                continue;
            int d = root((uint32_t)(x * x + y * y) * 256) - mid;
            int cover = half + 8 - (d < 0 ? -d : d);
            if (cover <= 0)
                continue;
            if (cover > 16)
                cover = 16;
            uint32_t c = angle(x, y) < upto ? GREEN : 0x2a2a2eu;
            row[cx + x] = gfx_mix(c, row[cx + x], (uint32_t)(fade * cover / 16));
        }
    }
}

/* A lightning bolt, 76 by 140, its middle at (cx, cy): six corners, in quarter pixels, filled with
 * sixteen samples a pixel for smooth edges. */
static void bolt(struct gfx_surface *s, int cx, int cy, int fade)
{
    static const int16_t px[6] = { 56, -152, -16, -56, 152, 16 };
    static const int16_t py[6] = { -280, 40, 40, 280, -40, -40 };
    for (int y = -70; y < 70; y++) {
        if (cy + y < 0 || cy + y >= s->h)
            continue;
        uint32_t *row = s->px + (cy + y) * s->stride;
        for (int x = -38; x < 38; x++) {
            if (cx + x < 0 || cx + x >= s->w)
                continue;
            int hits = 0;
            for (int j = 0; j < 4; j++)
                for (int i = 0; i < 4; i++) {
                    int qx = x * 4 + i, qy = y * 4 + j, in = 0;
                    for (int k = 0, m = 5; k < 6; m = k++)          /* crossings to the right */
                        if ((py[k] > qy) != (py[m] > qy) &&
                            qx < px[k] + (px[m] - px[k]) * (qy - py[k]) / (py[m] - py[k]))
                            in = !in;
                    hits += in;
                }
            if (hits)
                row[cx + x] = gfx_mix(GREEN, row[cx + x], (uint32_t)(fade * hits / 16));
        }
    }
}

void chargeanim_draw(struct gfx_surface *s, int ox, int oy, uint32_t now)
{
    uint32_t age = now - t0;
    int fade = age < FADE_MS ? (int)(age * 255 / FADE_MS)
             : age > SHOW_MS - FADE_MS ? (age < SHOW_MS ? (int)((SHOW_MS - age) * 255 / FADE_MS) : 0) : 255;
    int cx = screen_surface()->w / 2 - ox, cy = screen_surface()->h / 2 - oy;
    gfx_fill_rect(s, 0, 0, s->w, s->h, 0);
    /* Fills quickly, then settles: 1 - (1 - t) squared. */
    int t = age >= FILL_MS ? 1024 : (int)(age * 1024 / FILL_MS);
    int left = 1024 - t;
    int eased = 1024 - (int)((uint32_t)(left * left) >> 10);
    int shown = level * eased / 1024;
    ring(s, cx, cy, shown * TURN / 100, fade);
    bolt(s, cx, cy, fade);
}

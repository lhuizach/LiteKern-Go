/* The loading ring (kernel/loader.h). Integers only; each pixel of its square
 * is worked out once a frame: how much of it the ring covers (smooth edges),
 * and how far behind the ring's head it is (the tail's fade). */
#include "kernel/loader.h"

#define TURN 1024               /* one whole turn, in this angle's units */
#define TURN_MS 900
#define TAIL 800                /* how far back the tail reaches */
#define TRACK 34                /* the faint whole ring under it, 0..255 */
#define LEAD 40                 /* the head's soft front edge */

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

/* The angle of (x, y), clockwise from 3 o'clock, 0..TURN-1. Near enough (within 4 degrees):
 * in each eighth of the circle it goes evenly with the shorter side over the longer one. */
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
    return a & (TURN - 1);
}

void loader_draw(struct gfx_surface *s, int cx, int cy, int r, int thick, uint32_t colour, uint32_t now_ms)
{
    int head = (int)(now_ms % TURN_MS * TURN / TURN_MS);
    int mid = r * 16 - thick * 8, half = thick * 8;     /* in 1/16 px */
    for (int y = -r - 1; y <= r + 1; y++) {
        if (cy + y < 0 || cy + y >= s->h)
            continue;
        uint32_t *row = s->px + (cy + y) * s->stride;
        for (int x = -r - 1; x <= r + 1; x++) {
            if (cx + x < 0 || cx + x >= s->w)
                continue;
            int d = root((uint32_t)(x * x + y * y) * 256) - mid;
            int cover = half + 8 - (d < 0 ? -d : d);    /* 16: the whole pixel is on the ring */
            if (cover <= 0)
                continue;
            if (cover > 16)
                cover = 16;
            int behind = (head - angle(x, y)) & (TURN - 1);
            int k = behind < TAIL ? 256 - behind * 256 / TAIL : 0;      /* squared: a bright head, a quick fade */
            int a = TRACK + (255 - TRACK) * k * k / 65536;
            if (behind > TURN - LEAD)
                a = TRACK + (behind - (TURN - LEAD)) * (255 - TRACK) / LEAD;
            row[cx + x] = gfx_mix(colour, row[cx + x], (uint32_t)(a * cover / 16));
        }
    }
}

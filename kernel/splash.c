#include "kernel/splash.h"
#include "kernel/console.h"
#include "kernel/gfx.h"
#include "kernel/icon.h"
#include "kernel/loader.h"
#include "kernel/pmm.h"
#include "kernel/printk.h"
#include "kernel/screen.h"
#include "kernel/string.h"
#include "kernel/theme.h"
#include "kernel/timing.h"
#include "defaults.h"           /* DEFAULT_SPLASH */

/* The boot screen (LiteKern Go): black, the LiteKern Go icon, and under it the
 * system's own loading ring (kernel/loader.h) until the first screen, which it
 * cross-fades into. Nothing else moves. The steps of the boot call
 * splash_progress(), which draws a frame; the rest of the time,
 * splash_fade_begin() draws frames until HOLD_MS. */

#define BG          0x000000
#define HOLD_MS     10000       /* shown at least this long, however quick the start */
#define CROSS_MS    600         /* into the lock screen or the home screen */

#define LOGO        192         /* the icon, drawn this big (it's built in at 256) */
#define LOGO_LIFT   70          /* its middle this far above the screen's */
#define RING_R      34
#define RING_W      8
#define RING_GAP    96          /* from the icon's bottom edge to the ring's middle */

/* assets/splash.json, built in (tools/icons2c.py) */
extern const struct icon splash_images[];
extern const int splash_images_count;
static uint32_t logo[LOGO * LOGO];
static int logo_ready;

static int active, brief;
static uint32_t started_ms;
static struct gfx_surface from, to;     /* the cross-fade: the splash, and what comes next */

/* Smoothstep, 0..1024, in whole numbers. */
static int ease_in_out(int x)
{
    return ((x * x >> 10) * (3072 - 2 * x)) >> 10;
}

/* ---- one frame ------------------------------------------------------------------------------------- */

static void load_logo(void)
{
    for (int i = 0; i < splash_images_count && !logo_ready; i++)
        if (!strcmp(splash_images[i].name, "logo")) {
            gfx_scale_argb(splash_images[i].px, splash_images[i].w, splash_images[i].h, splash_images[i].w,
                           logo, LOGO, LOGO);
            logo_ready = 1;
        }
}

static void frame(uint32_t t)
{
    struct gfx_surface *s = screen_surface();
    int mx = s->w / 2, my = s->h / 2 - LOGO_LIFT;
    int ix = mx - LOGO / 2, iy = my - LOGO / 2;

    load_logo();
    gfx_fill_rect(s, ix, iy, LOGO, LOGO, BG);
    if (logo_ready)
        gfx_blit_alpha(s, ix, iy, logo, LOGO, LOGO, LOGO);
    screen_damage(ix, iy, LOGO, LOGO);

    int ry = iy + LOGO + RING_GAP, box = RING_R + 2;
    gfx_fill_rect(s, mx - box, ry - box, 2 * box, 2 * box, BG);
    loader_draw(s, mx, ry, RING_R, RING_W, theme_get()->accent_bg, t);
    screen_damage(mx - box, ry - box, 2 * box, 2 * box);
    screen_present();
}

void splash_preview(uint32_t t_ms)
{
    if (screen_ready())
        frame(t_ms);
}

void splash_start(void)
{
    if (strcmp(DEFAULT_SPLASH, "logo") || !screen_ready()) {
        kprintf("splash: none (the boot log)\n");
        return;
    }
    console_set_visible(0);         /* still recorded: the Log app shows it */
    struct gfx_surface *s = screen_surface();
    gfx_fill_rect(s, 0, 0, s->w, s->h, BG);
    screen_damage_all();
    started_ms = uptime_ms();
    if (brief)
        frame(HOLD_MS);             /* the tests: the finished picture at once */
    else
        frame(0);
    active = 1;
    kprintf("splash: logo\n");
}

/* The steps of the boot: a frame at the time it is. */
void splash_progress(int percent)
{
    (void)percent;
    if (active && !brief)
        frame(uptime_ms() - started_ms);
}

int splash_active(void)
{
    return active;
}

static int copy_screen(struct gfx_surface *dst)
{
    struct gfx_surface *s = screen_surface();
    if (!dst->px) {
        uint32_t bytes = (uint32_t)s->w * (uint32_t)s->h * 4;
        uintptr_t phys = pmm_alloc_contiguous((bytes + PAGE_SIZE - 1) / PAGE_SIZE);
        if (!phys)
            return -1;
        *dst = (struct gfx_surface){ (uint32_t *)phys, s->w, s->h, s->w };
    }
    gfx_blit(dst, 0, 0, s, 0, 0, s->w, s->h);
    return 0;
}

static void free_screen(struct gfx_surface *b)
{
    if (!b->px)
        return;
    uint32_t bytes = (uint32_t)b->w * (uint32_t)b->h * 4;
    for (uint32_t off = 0; off < bytes; off += PAGE_SIZE)
        pmm_free((uintptr_t)b->px + off);
    b->px = 0;
}

void splash_set_brief(int on)
{
    brief = on;
}

int splash_fade_begin(void)
{
    if (!active || brief)
        return 0;
    for (;;) {                      /* the animation goes on until the hold is over */
        uint32_t t = uptime_ms() - started_ms;
        if (t >= HOLD_MS)
            break;
        frame(t);
    }
    frame(HOLD_MS);                 /* the last picture */
    if (copy_screen(&from))
        return 0;                   /* no memory: it just cuts across */
    screen_hold(1);
    return 1;
}

/* a * n + b * (256 - n) for every colour in a pixel at once (two at a time in a 32-bit word), n 0..256 */
static inline uint32_t lerp_px(uint32_t a, uint32_t b, uint32_t n)
{
    uint32_t rb = ((a & 0x00ff00ffu) * n + (b & 0x00ff00ffu) * (256 - n)) >> 8;
    uint32_t g = ((a & 0x0000ff00u) * n + (b & 0x0000ff00u) * (256 - n)) >> 8;
    return (rb & 0x00ff00ffu) | (g & 0x0000ff00u);
}

void splash_fade_end(void)
{
    screen_hold(0);
    struct gfx_surface *s = screen_surface();
    if (from.px && !copy_screen(&to)) {
        uint32_t t0 = uptime_ms();
        for (;;) {
            uint32_t t = uptime_ms() - t0;
            if (t >= CROSS_MS)
                break;
            uint32_t n = (uint32_t)ease_in_out((int)(t * 1024 / CROSS_MS)) >> 2;   /* 0..256, soft at both ends */
            for (int y = 0; y < s->h; y++) {
                uint32_t *d = s->px + (size_t)y * s->stride, *f = from.px + (size_t)y * from.stride,
                         *nx = to.px + (size_t)y * to.stride;
                for (int x = 0; x < s->w; x++)
                    d[x] = lerp_px(nx[x], f[x], n);
            }
            screen_damage_all();
            screen_present();
        }
        gfx_blit(s, 0, 0, &to, 0, 0, s->w, s->h);
    }
    screen_damage_all();
    screen_present();
    free_screen(&from);
    free_screen(&to);
    kprintf("splash: faded out\n");
}

void splash_end(void)
{
    active = 0;
}

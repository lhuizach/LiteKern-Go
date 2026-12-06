/* Mockups for docs/UI-OVERHAUL-PLAN.md: pictures of the proposed screens, drawn with the phone's
 * own gfx, font and theme code. Not part of the build, and not app code.
 * Run (in WSL, after make -f platform/Makefile and tools' today/ screenshots):
 *   python3 docs/mockups/ui-overhaul/render.py
 * The app icons are cut out of a real home screen screenshot; the thumbnails in the app switcher are
 * real screenshots. Everything else is drawn here with sample data. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/gfx.h"
#include "kernel/text.h"
#include "kernel/theme.h"

#define W 720
#define H 1280
#define TOP 56              /* the status bar */
#define SIDE 24
#define PAD 24
#define ROW 96
#define RAD 28
#define BAR 112

static uint32_t px[W * H];
static struct gfx_surface S = { px, W, H, W };
static const char *in_dir, *out_dir;
static uint32_t status_bar[W * TOP];
static unsigned char home_raw[W * H * 3];       /* a real home screen: the app icons and the clock */
static unsigned char lock_raw[W * H * 3];

static const struct theme *T(void) { return theme_get(); }
static uint32_t bg(void) { return T()->light ? 0xf0f0f3 : T()->window_bg; }
static uint32_t card_col(void) { return T()->light ? 0xffffff : 0x323237; }
static uint32_t dim_col(void) { return T()->fg_dim; }
static uint32_t track_col(void) { return T()->light ? 0xd4d4d6 : 0x55555a; }
static uint32_t tint(uint32_t col, int pct) { return gfx_mix(col, bg(), pct * 255 / 100); }

/* --- anti-aliased arcs and discs ------------------------------------------------------- */
static void shape(int cx, int cy, int r0, int r1, int up_only, uint32_t col)
{
    for (int y = cy - r1; y <= cy + r1; y++)
        for (int x = cx - r1; x <= cx + r1; x++) {
            int n = 0;
            for (int j = 0; j < 4; j++)
                for (int i = 0; i < 4; i++) {
                    int dx = (x - cx) * 8 + i * 2 - 3, dy = (y - cy) * 8 + j * 2 - 3;
                    int d = dx * dx + dy * dy;
                    if (d <= r1 * r1 * 64 && d >= r0 * r0 * 64 && (!up_only || (dy < 0 && abs(dx) <= -dy)))
                        n++;
                }
            if (n && x >= 0 && y >= 0 && x < W && y < H)
                px[y * W + x] = gfx_mix(col, px[y * W + x], n * 255 / 16);
        }
}
static void disc(int cx, int cy, int r, uint32_t col) { shape(cx, cy, 0, r, 0, col); }
static void ring(int cx, int cy, int r, int w, uint32_t col) { shape(cx, cy, r - w, r, 0, col); }
static void line(int x0, int y0, int x1, int y1, int w, uint32_t col) { gfx_thick_line(&S, x0, y0, x1, y1, w, col); }
static void rr(int x, int y, int w, int h, int r, uint32_t col) { gfx_fill_round_rect(&S, x, y, w, h, r, col); }
static void centred(int cx, int y, const char *s, enum text_style st, uint32_t col)
{
    text_draw(&S, cx - text_width(s, st) / 2, y, s, st, col);
}
static void ctext(int cx, int cy, const char *s, enum text_style st, uint32_t col)
{
    centred(cx, cy - text_height(st) / 2, s, st, col);
}

/* --- pictures ---------------------------------------------------------------------------- */
static void clear(uint32_t col)
{
    for (int i = 0; i < W * H; i++)
        px[i] = col;
}

/* The same area of a raw RGB picture (w x h), averaged into a dw x dh box at x, y, with rounded corners. */
static void blit_raw(const unsigned char *raw, int w, int h, int sx, int sy, int sw, int sh, int x, int y, int dw, int dh, int r)
{
    for (int j = 0; j < dh; j++)
        for (int i = 0; i < dw; i++) {
            int x0 = sx + i * sw / dw, x1 = sx + (i + 1) * sw / dw, y0 = sy + j * sh / dh, y1 = sy + (j + 1) * sh / dh;
            int R = 0, G = 0, B = 0, n = 0;
            if (x1 == x0)
                x1++;
            if (y1 == y0)
                y1++;
            for (int v = y0; v < y1 && v < h; v++)
                for (int u = x0; u < x1 && u < w; u++, n++) {
                    const unsigned char *p = raw + ((size_t)v * w + u) * 3;
                    R += p[0], G += p[1], B += p[2];
                }
            if (n && x + i >= 0 && x + i < W && y + j >= 0 && y + j < H)
                px[(y + j) * W + x + i] = (uint32_t)(R / n) << 16 | (uint32_t)(G / n) << 8 | (uint32_t)(B / n);
        }
    if (r)
        gfx_round_corners(&S, x, y, dw, dh, r, bg());
}

static unsigned char *load_raw(const char *name, unsigned char *buf)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s.rgb", in_dir, name);
    FILE *f = fopen(path, "rb");
    if (!f || fread(buf, 1, (size_t)W * H * 3, f) != (size_t)W * H * 3) {
        fprintf(stderr, "no picture %s\n", path);
        exit(1);
    }
    fclose(f);
    return buf;
}

/* A wallpaper into a box, cropped (not squashed) to the box's shape. */
static void wallpaper(const char *name, int x, int y, int w, int h, int r)
{
    static unsigned char raw[W * H * 3];
    load_raw(name, raw);
    int sw = W, sh = W * h / w;
    if (sh > H)
        sh = H, sw = H * w / h;
    blit_raw(raw, W, H, (W - sw) / 2, (H - sh) / 2, sw, sh, x, y, w, h, r);
}

/* A screenshot of an app as a thumbnail of the whole screen, into a w-wide box. */
static void thumb(const char *name, int x, int y, int w, int r)
{
    static unsigned char raw[W * H * 3];
    load_raw(name, raw);
    blit_raw(raw, W, H, 0, 0, W, H, x, y, w, w * H / W, r);
}

/* App icons, cut from the real home screen: the grid's cell (col, row) on page one, or the dock. */
static const char *const app_names[16] = { "Calculator", "Clock", "Blocksmith", "Task Manager", "R3lay", "Camera",
    "LiteConnekt", "Family", "Brickfit", "Snake", "Stackfall", "Traffic Racer", "Music", "Weather", "Melon Knife", "LiteSuite" };
enum { A_CALC, A_CLOCK, A_BLOCK, A_TASK, A_R3LAY, A_CAMERA, A_CONNEKT, A_FAMILY, A_BRICK, A_SNAKE, A_STACK, A_RACER, A_MUSIC,
       A_WEATHER, A_MELON, A_SUITE, A_FILES, A_BROWSER, A_GALLERY, A_SETTINGS };

/* The cut-out has the wallpaper in its corners, so icons go on a card in the mockups and the corners are
 * painted in the card's colour: callers pass the colour that is behind. */
static void icon_on(int app, int x, int y, int size, uint32_t behind)
{
    int cx, cy;
    if (app < 16)
        cx = 108 + 168 * (app % 4), cy = 428 + 184 * (app / 4);
    else
        cx = 108 + 168 * (app - 16), cy = 1188;
    int src = 84;
    blit_raw(home_raw, W, H, cx - src / 2, cy - src / 2 - 4, src, src, x, y, size, size, 0);
    gfx_round_corners(&S, x, y, size, size, size * 24 / 100, behind);
}

/* --- icons and glyphs ---------------------------------------------------------------------- */
static void chevron(int x, int cy)
{
    line(x - 10, cy - 10, x, cy, 4, dim_col());
    line(x, cy, x - 10, cy + 10, 4, dim_col());
}
static void arrow_back(int cx, int cy, uint32_t col)
{
    line(cx + 5, cy - 12, cx - 7, cy, 5, col);
    line(cx - 7, cy, cx + 5, cy + 12, 5, col);
}
static void plus(int cx, int cy, int s, int w, uint32_t col)
{
    line(cx - s, cy, cx + s, cy, w, col);
    line(cx, cy - s, cx, cy + s, w, col);
}
static void play(int cx, int cy, int s, uint32_t col)
{
    for (int i = -s; i <= s; i++)
        line(cx - s / 2 + (s - abs(i)) * 0, cy + i, cx - s / 2 + (s - abs(i)) * 2 * 3 / 4 + 1, cy + i, 2, col);
}
static void pause_g(int cx, int cy, int s, uint32_t col)
{
    rr(cx - s / 2 - s / 3, cy - s, s / 2, 2 * s, 3, col);
    rr(cx + s / 3 - s / 6, cy - s, s / 2, 2 * s, 3, col);
}
static void skip(int cx, int cy, int s, int dir, uint32_t col)
{
    for (int i = -s; i <= s; i++) {
        int w = (s - abs(i)) * 3 / 2;
        line(cx - dir * s / 2, cy + i, cx - dir * s / 2 + dir * w, cy + i, 2, col);
    }
    rr(cx + dir * s - 3, cy - s, 6, 2 * s, 2, col);
}
static void cloud(int cx, int cy, int s, uint32_t col)
{
    disc(cx - s / 3, cy + s / 8, s / 3, col);
    disc(cx + s / 6, cy - s / 6, s / 2, col);
    disc(cx + s / 2, cy + s / 8, s / 3, col);
    rr(cx - s / 3, cy + s / 8 - 2, s / 3 + s / 2 + 2, s / 3 + 2, s / 6, col);
}
static void sun_g(int cx, int cy, int r, uint32_t col)
{
    disc(cx, cy, r, col);
    for (int k = 0; k < 8; k++) {
        static const int d[8][2] = { { 10, 0 }, { 7, 7 }, { 0, 10 }, { -7, 7 }, { -10, 0 }, { -7, -7 }, { 0, -10 }, { 7, -7 } };
        line(cx + d[k][0] * r * 17 / 100, cy + d[k][1] * r * 17 / 100, cx + d[k][0] * r * 22 / 100, cy + d[k][1] * r * 22 / 100, 4, col);
    }
}
static void wifi_g(int cx, int cy, uint32_t f)
{
    shape(cx, cy + 12, 22, 26, 1, f);
    shape(cx, cy + 12, 12, 16, 1, f);
    disc(cx, cy + 10, 4, f);
}
static void plane_g(int cx, int cy, uint32_t f)
{
    line(cx - 20, cy, cx + 20, cy, 6, f);
    line(cx - 4, cy - 22, cx + 6, cy, 6, f);
    line(cx - 4, cy + 22, cx + 6, cy, 6, f);
    line(cx - 20, cy - 8, cx - 12, cy, 5, f);
}
static void lock_g(int cx, int cy, uint32_t f, uint32_t back)
{
    shape(cx, cy - 6, 7, 11, 0, f);
    rr(cx - 12, cy - 6, 24, 8, 0, back);
    line(cx - 9, cy - 6, cx - 9, cy, 4, f);
    line(cx + 9, cy - 6, cx + 9, cy, 4, f);
    rr(cx - 15, cy - 1, 30, 20, 5, f);
}
static void moon_g(int cx, int cy, uint32_t f, uint32_t back)
{
    disc(cx, cy, 16, f);
    disc(cx + 8, cy - 6, 14, back);
}
static void bell_g(int cx, int cy, uint32_t f)
{
    shape(cx, cy - 2, 0, 14, 0, f);
    rr(cx - 14, cy - 2, 28, 16, 3, f);
    rr(cx - 18, cy + 12, 36, 5, 2, f);
    disc(cx, cy + 20, 4, f);
}
static void sound_g(int cx, int cy, uint32_t f)
{
    rr(cx - 18, cy - 7, 10, 14, 2, f);
    line(cx - 10, cy - 7, cx + 2, cy - 17, 6, f);
    line(cx - 10, cy + 7, cx + 2, cy + 17, 6, f);
    line(cx + 2, cy - 17, cx + 2, cy + 17, 6, f);
    shape(cx + 4, cy, 10, 14, 0, f);
}
static void bright_g(int cx, int cy, uint32_t f) { sun_g(cx, cy, 8, f); }
static void bolt_g(int cx, int cy, uint32_t f)
{
    line(cx + 6, cy - 20, cx - 8, cy + 3, 6, f);
    line(cx - 8, cy + 3, cx + 6, cy + 3, 6, f);
    line(cx + 6, cy + 3, cx - 6, cy + 22, 6, f);
}
static void bt_g(int cx, int cy, uint32_t f)
{
    line(cx - 10, cy - 10, cx + 10, cy + 10, 5, f);
    line(cx - 10, cy + 10, cx + 10, cy - 10, 5, f);
    line(cx, cy - 22, cx, cy + 22, 5, f);
    line(cx, cy - 22, cx + 10, cy - 10, 5, f);
    line(cx, cy + 22, cx + 10, cy + 10, 5, f);
}
static void timer_g(int cx, int cy, uint32_t f)
{
    ring(cx, cy + 3, 17, 4, f);
    line(cx, cy + 3, cx + 7, cy - 6, 4, f);
    rr(cx - 6, cy - 22, 12, 5, 2, f);
}
static void shot_g(int cx, int cy, uint32_t f)
{
    for (int sx = -1; sx <= 1; sx += 2)
        for (int sy = -1; sy <= 1; sy += 2) {
            line(cx + sx * 18, cy + sy * 18, cx + sx * 8, cy + sy * 18, 5, f);
            line(cx + sx * 18, cy + sy * 18, cx + sx * 18, cy + sy * 8, 5, f);
        }
}
static void flip_g(int cx, int cy, uint32_t f)
{
    shape(cx, cy, 14, 18, 0, f);
    gfx_fill_rect(&S, cx - 22, cy - 3, 44, 6, 0);
    line(cx - 18, cy - 3, cx - 10, cy - 12, 4, f);
    line(cx + 18, cy + 3, cx + 10, cy + 12, 4, f);
}
static void mic_g(int cx, int cy, uint32_t f)
{
    rr(cx - 8, cy - 20, 16, 28, 8, f);
    shape(cx, cy - 2, 12, 15, 0, f);
    gfx_fill_rect(&S, cx - 18, cy - 20, 36, 18, tint(0, 0));
}
static void check(int cx, int cy, uint32_t col)
{
    line(cx - 10, cy, cx - 2, cy + 9, 5, col);
    line(cx - 2, cy + 9, cx + 12, cy - 10, 5, col);
}
static void trash_g(int cx, int cy, uint32_t f)
{
    rr(cx - 12, cy - 10, 24, 28, 4, f);
    rr(cx - 17, cy - 16, 34, 5, 2, f);
}

/* --- the kit ---------------------------------------------------------------------------- */
static void screen_bg(void)
{
    clear(bg());
    memcpy(px, status_bar, sizeof(status_bar));
}
/* The bar: a title in large type, a round back button when there is somewhere to go up to, and an
 * action word or two at the right. */
static void topbar(const char *title, int back, const char *action)
{
    screen_bg();
    int x = SIDE + 8;
    if (back) {
        int cx = SIDE + 36, cy = TOP + BAR / 2;
        disc(cx, cy, 36, T()->light ? 0xdededf : 0x3c3c41);
        arrow_back(cx, cy, T()->fg);
        x = SIDE + 96;
    }
    (void)x;
    centred(W / 2, TOP + (BAR - text_height(TEXT_HEADING)) / 2, title, TEXT_HEADING, T()->fg);   /* the owner chose a centred title */
    if (action)
        text_draw(&S, W - SIDE - 8 - text_width(action, TEXT_BOLD), TOP + (BAR - text_height(TEXT_BOLD)) / 2, action, TEXT_BOLD, T()->accent);
}
static int caption(int y, const char *s)
{
    text_draw(&S, SIDE + PAD, y, s, TEXT_SMALL, dim_col());
    return y + text_height(TEXT_SMALL) + 10;
}
static int footnote(int y, const char *s)
{
    text_draw(&S, SIDE + PAD, y - 12, s, TEXT_SMALL, dim_col());
    return y + text_height(TEXT_SMALL) + 8;
}

static void toggle(int right, int cy, int on)
{
    int sw = 96, sh = 52, x = right - sw, y = cy - sh / 2;
    rr(x, y, sw, sh, sh / 2, on ? T()->accent_bg : track_col());
    disc(on ? x + sw - sh / 2 : x + sh / 2, cy, sh / 2 - 6, 0xffffff);
}

enum kind { R_NAV, R_VALUE, R_SWITCH_ON, R_SWITCH_OFF, R_CHECK, R_ACTION, R_DANGER, R_NONE, R_ICONAPP };
struct row {
    enum kind kind;
    const char *label, *value, *sub;
    int app;            /* R_ICONAPP: an app's icon, 60 px, before the label */
    int glyph;          /* 1..: a coloured square with a letter-like glyph, see colour_sq */
};

static int row_height(const struct row *r) { return r->sub ? 112 : ROW; }

static int group(int y, const struct row *r, int n)
{
    int w = W - 2 * SIDE, h = 0;
    for (int i = 0; i < n; i++)
        h += row_height(&r[i]);
    rr(SIDE, y, w, h, RAD, card_col());
    int ry = y;
    for (int i = 0; i < n; i++, r++) {
        int rh = row_height(r), cy = ry + rh / 2, x = SIDE + PAD, right = SIDE + w - PAD;
        if (r->kind == R_ICONAPP) {
            icon_on(r->app, x, cy - 30, 60, card_col());
            x += 84;
        }
        if (i)
            gfx_fill_rect(&S, x, ry, right + PAD - x, 1, T()->light ? 0xe4e4e7 : 0x44444a);
        uint32_t col = r->kind == R_ACTION ? T()->accent : r->kind == R_DANGER ? T()->destructive : T()->fg;
        int vr = right;
        if (r->kind == R_NAV) {
            chevron(right - 2, cy);
            vr = right - 32;
        } else if (r->kind == R_SWITCH_ON || r->kind == R_SWITCH_OFF) {
            toggle(right, cy, r->kind == R_SWITCH_ON);
        } else if (r->kind == R_CHECK) {
            check(right - 14, cy, T()->accent);
        }
        if (r->sub) {
            text_draw(&S, x, cy - 40, r->label, TEXT_BODY, col);
            text_draw(&S, x, cy + 4, r->sub, TEXT_SMALL, dim_col());
        } else {
            text_draw(&S, x, cy - text_height(TEXT_BODY) / 2, r->label, TEXT_BODY, col);
        }
        if (r->value && r->kind != R_SWITCH_ON && r->kind != R_SWITCH_OFF)
            text_draw(&S, vr - text_width(r->value, TEXT_BODY), cy - text_height(TEXT_BODY) / 2, r->value, TEXT_BODY, dim_col());
        ry += rh;
    }
    return y + h + 28;
}
#define GROUP(y, ...) group(y, (const struct row[]){ __VA_ARGS__ }, \
                            (int)(sizeof((const struct row[]){ __VA_ARGS__ }) / sizeof(struct row)))

static void slider_h(int x, int cy, int w, int pct)
{
    rr(x, cy - 7, w, 14, 7, track_col());
    rr(x, cy - 7, w * pct / 100 + 7, 14, 7, T()->accent_bg);
    if (T()->light)
        disc(x + w * pct / 100, cy, 26, 0xb5b5ba);
    disc(x + w * pct / 100, cy, 24, 0xffffff);
}

/* Tabs: a pill-shaped segmented control at y, spanning x..x+w. */
static void tabs(int x, int y, int w, const char *const *names, int n, int on)
{
    rr(x, y, w, 72, 36, card_col());
    for (int i = 0; i < n; i++) {
        int tx = x + 6 + i * (w - 12) / n, cw = (w - 12) / n;
        if (i == on)
            rr(tx, y + 6, cw, 60, 30, T()->accent_bg);
        ctext(tx + cw / 2, y + 36, names[i], TEXT_BOLD, i == on ? 0xffffff : T()->fg);
    }
}

/* A full-width pill button (the main thing to do), and a round one. */
static void pill(int x, int y, int w, int h, const char *label, int primary)
{
    rr(x, y, w, h, h / 2, primary ? T()->accent_bg : card_col());
    ctext(x + w / 2, y + h / 2, label, TEXT_BOLD, primary ? 0xffffff : T()->fg);
}
static void round_btn(int cx, int cy, int r, uint32_t col) { disc(cx, cy, r, col); }

static void save(const char *name)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s.ppm", out_dir, name);
    FILE *f = fopen(path, "wb");
    if (!f)
        exit(1);
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (int i = 0; i < W * H; i++) {
        unsigned char c[3] = { (unsigned char)(px[i] >> 16), (unsigned char)(px[i] >> 8), (unsigned char)px[i] };
        fwrite(c, 1, 3, f);
    }
    fclose(f);
}

#define Y0 (TOP + BAR + 4)

/* =========================================================================================
 * Stage 1: the apps
 * ======================================================================================= */

/* Calculator: the keys on cards, the sum above the answer, no card around the display. */
static void calculator(const char *file)
{
    screen_bg();
    text_draw(&S, W - SIDE - 8 - text_width("12 " TEXT_TIMES " 7", TEXT_BODY), TOP + 150, "12 " TEXT_TIMES " 7", TEXT_BODY, dim_col());
    text_draw(&S, W - SIDE - 8 - text_width("84", TEXT_LARGE), TOP + 200, "84", TEXT_LARGE, T()->fg);
    static const char *const keys[5][4] = { { "C", "Del", "%", TEXT_DIVIDE }, { "7", "8", "9", TEXT_TIMES },
        { "4", "5", "6", TEXT_MINUS }, { "1", "2", "3", "+" }, { "+/" TEXT_MINUS, "0", ".", "=" } };
    int kw = 156, kh = 124, gap = 16, y0 = 508;
    for (int r = 0; r < 5; r++)
        for (int c = 0; c < 4; c++) {
            int x = SIDE + c * (kw + gap), y = y0 + r * (kh + gap);
            const char *k = keys[r][c];
            uint32_t col = card_col(), fg = T()->fg;
            if (c == 3 && r < 4)
                col = tint(T()->accent_bg, 45), fg = T()->accent;
            if (r == 4 && c == 3)
                col = T()->accent_bg, fg = 0xffffff;
            if (r == 0 && c == 0)
                col = tint(T()->destructive, 30), fg = T()->destructive;
            rr(x, y, kw, kh, 44, col);
            ctext(x + kw / 2, y + kh / 2, k, TEXT_HEADING, fg);
        }
    save(file);
}

static void clock_alarm(const char *file)
{
    topbar("Clock", 0, "Add");
    static const char *const t[] = { "Alarm", "Timer", "Stopwatch" };
    tabs(SIDE, Y0, W - 2 * SIDE, t, 3, 0);
    int y = Y0 + 72 + 28;
    static const struct { const char *time, *name; int on; } al[] = { { "07:30", "School, Mon to Fri", 1 }, { "09:00", "Weekend, Sat and Sun", 0 },
        { "21:30", "Bedtime, every day", 1 } };
    for (int i = 0; i < 3; i++) {
        rr(SIDE, y, W - 2 * SIDE, 148, RAD, card_col());
        text_draw(&S, SIDE + PAD, y + 22, al[i].time, TEXT_LARGE, al[i].on ? T()->fg : dim_col());
        text_draw(&S, SIDE + PAD, y + 100, al[i].name, TEXT_SMALL, dim_col());
        toggle(W - SIDE - PAD, y + 74, al[i].on);
        y += 148 + 20;
    }
    y = footnote(y + 8, "The next one goes off in 8 h 14 min.");
    save(file);
}

static void gallery(const char *file)
{
    topbar("Gallery", 0, 0);
    static const char *const wp[] = { "veil", "lumen", "halo", "ember", "aurora", "dusk", "veil", "lumen", "halo", "ember", "aurora", "dusk",
                                      "veil", "lumen", "halo" };
    int g = 6, tw = (W - 2 * SIDE - 2 * g) / 3, y = Y0;
    for (int i = 0; i < 15; i++)
        wallpaper(wp[i], SIDE + (i % 3) * (tw + g), y + (i / 3) * (tw + g), tw, tw, 18);
    /* a caption: how many */
    centred(W / 2, y + 5 * (tw + g) + 20, "15 pictures", TEXT_SMALL, dim_col());
    save(file);
}

static void camera(const char *file)
{
    screen_bg();
    wallpaper("dusk", 0, TOP, W, 910, 0);
    /* the top: a back button and the two modes */
    disc(SIDE + 36, TOP + 64, 36, gfx_mix(0x000000, 0x8a8a8a, 150));
    arrow_back(SIDE + 36, TOP + 64, 0xffffff);
    static const char *const m[] = { "Fast", "Full size" };
    rr(W - SIDE - 300, TOP + 28, 300, 72, 36, gfx_mix(0x000000, 0x555555, 170));
    rr(W - SIDE - 300 + 6, TOP + 34, 144, 60, 30, 0xffffff);
    ctext(W - SIDE - 300 + 78, TOP + 64, m[0], TEXT_BOLD, 0x1c1c1e);
    ctext(W - SIDE - 300 + 222, TOP + 64, m[1], TEXT_BOLD, 0xffffff);
    /* the focus square */
    for (int k = 0; k < 4; k++) {
        int sx = k & 1 ? 1 : -1, sy = k & 2 ? 1 : -1;
        line(360 + sx * 60, 520 + sy * 60, 360 + sx * 30, 520 + sy * 60, 4, 0xffe14d);
        line(360 + sx * 60, 520 + sy * 60, 360 + sx * 60, 520 + sy * 30, 4, 0xffe14d);
    }
    /* the bottom strip: last picture, shutter, front/back */
    int by = TOP + 910;
    gfx_fill_rect(&S, 0, by, W, H - by, 0x000000);
    wallpaper("lumen", 56, by + 88, 112, 112, 24);
    ring(360, by + 144, 62, 6, 0xffffff);
    disc(360, by + 144, 48, 0xffffff);
    disc(W - 112, by + 144, 44, 0x2c2c30);
    flip_g(W - 112, by + 144, 0xffffff);
    save(file);
}

static void music(const char *file)
{
    topbar("Music", 0, 0);
    static const char *const t[] = { "Library", "Online" };
    tabs(SIDE, Y0, W - 2 * SIDE, t, 2, 0);
    int y = Y0 + 72 + 28;
    y = GROUP(y, { R_NONE, "Midnight City", 0, "M83, 4:03" }, { R_NONE, "Little Dark Age", 0, "MGMT, 4:59" },
                 { R_NONE, "Sunflower", 0, "Post Malone, 2:38" });
    y = caption(y, "Tools");
    GROUP(y, { R_ACTION, "Test the microphone", 0, 0 }, { R_ACTION, "Look for songs again", 0, 0 });
    /* the player, fixed at the bottom */
    int py = H - 370;
    rr(SIDE, py, W - 2 * SIDE, 346, RAD, card_col());
    text_draw(&S, SIDE + PAD, py + 24, "Midnight City", TEXT_BOLD, T()->fg);
    text_draw(&S, SIDE + PAD, py + 64, "M83", TEXT_SMALL, dim_col());
    slider_h(SIDE + PAD + 12, py + 138, W - 2 * SIDE - 2 * PAD - 24, 38);
    text_draw(&S, SIDE + PAD, py + 170, "1:32", TEXT_SMALL, dim_col());
    text_draw(&S, W - SIDE - PAD - text_width("4:03", TEXT_SMALL), py + 170, "4:03", TEXT_SMALL, dim_col());
    int cy = py + 270;
    round_btn(W / 2 - 160, cy, 44, T()->light ? 0xe4e4e7 : 0x44444a);
    skip(W / 2 - 160, cy, 16, -1, T()->fg);
    round_btn(W / 2, cy, 56, T()->accent_bg);
    pause_g(W / 2, cy, 18, 0xffffff);
    round_btn(W / 2 + 160, cy, 44, T()->light ? 0xe4e4e7 : 0x44444a);
    skip(W / 2 + 160, cy, 16, 1, T()->fg);
    save(file);
}

static void weather(const char *file)
{
    topbar("London", 0, "Change");
    int y = Y0;
    rr(SIDE, y, W - 2 * SIDE, 300, RAD, card_col());
    cloud(SIDE + 190, y + 140, 150, T()->light ? 0xb6bdc9 : 0xe8ebf2);
    text_draw(&S, 360, y + 40, "10°", TEXT_LARGE, T()->fg);
    text_draw(&S, 360, y + 128, "Cloudy", TEXT_HEADING, T()->fg);
    text_draw(&S, 360, y + 184, "High 10°   Low 9°", TEXT_BODY, dim_col());
    y += 300 + 28;
    y = caption(y, "Next days");
    static const struct { const char *d, *hi, *lo; } f[] = { { "Tomorrow", "9", "7" }, { "Tuesday", "10", "6" }, { "Wednesday", "11", "9" } };
    rr(SIDE, y, W - 2 * SIDE, 3 * ROW, RAD, card_col());
    for (int i = 0; i < 3; i++) {
        int cy = y + i * ROW + ROW / 2;
        if (i)
            gfx_fill_rect(&S, SIDE + PAD, y + i * ROW, W - 2 * SIDE - 2 * PAD, 1, T()->light ? 0xe4e4e7 : 0x44444a);
        text_draw(&S, SIDE + PAD, cy - 15, f[i].d, TEXT_BODY, T()->fg);
        cloud(380, cy, 44, T()->light ? 0xb6bdc9 : 0xc9cfdc);
        char b[16];
        snprintf(b, sizeof(b), "%s°", f[i].lo);
        text_draw(&S, W - SIDE - PAD - text_width(b, TEXT_BODY), cy - 15, b, TEXT_BODY, dim_col());
        snprintf(b, sizeof(b), "%s°", f[i].hi);
        text_draw(&S, W - SIDE - PAD - 90 - text_width(b, TEXT_BODY), cy - 15, b, TEXT_BODY, T()->fg);
    }
    y += 3 * ROW + 28;
    y = GROUP(y, { R_ACTION, "Refresh", 0, 0 });
    footnote(y, "Updated just now. Weather from open-meteo.com.");
    save(file);
}

static void taskmgr(const char *file)
{
    topbar("Task Manager", 0, 0);
    int y = Y0;
    rr(SIDE, y, W - 2 * SIDE, 200, RAD, card_col());
    text_draw(&S, SIDE + PAD, y + 22, "Memory", TEXT_SMALL, dim_col());
    text_draw(&S, SIDE + PAD, y + 56, "577 MB", TEXT_LARGE, T()->fg);
    text_draw(&S, SIDE + PAD + 250, y + 90, "of 1.9 GB in use", TEXT_BODY, dim_col());
    rr(SIDE + PAD, y + 140, W - 2 * SIDE - 2 * PAD, 14, 7, track_col());
    rr(SIDE + PAD, y + 140, 200, 14, 7, T()->accent_bg);
    text_draw(&S, SIDE + PAD, y + 164, "Apps 5 MB   System 572 MB   Free 1.3 GB", TEXT_SMALL, dim_col());
    y += 200 + 28;
    y = caption(y, "Running, 3");
    y = GROUP(y, { R_ICONAPP, "Task Manager", "This app", "In front, 0.9% CPU, 5 MB", A_TASK },
                 { R_ICONAPP, "Music", "End", "Playing, 1.2% CPU, 14 MB", A_MUSIC },
                 { R_ICONAPP, "Weather", "End", "Background, 0.1% CPU, 8 MB", A_WEATHER });
    footnote(y, "Ending an app closes it without saving.");
    save(file);
}

static void browser(const char *file)
{
    screen_bg();
    int y = TOP + 10, h = 76;
    disc(SIDE + 38, y + h / 2, 38, card_col());
    arrow_back(SIDE + 38, y + h / 2, T()->fg);
    disc(SIDE + 38 + 86, y + h / 2, 38, card_col());
    arrow_back(SIDE + 38 + 86, y + h / 2, dim_col());
    rr(SIDE + 38 + 86 - 38, y, 76, h, 38, card_col());
    line(SIDE + 38 + 86 - 5, y + h / 2 - 12, SIDE + 38 + 86 + 7, y + h / 2, 5, dim_col());
    line(SIDE + 38 + 86 + 7, y + h / 2, SIDE + 38 + 86 - 5, y + h / 2 + 12, 5, dim_col());
    rr(SIDE + 38 + 86 + 54, y, W - 2 * SIDE - 150 - 86 - 54 + 38, h, 38, card_col());
    text_draw(&S, SIDE + 38 + 86 + 54 + 28, y + h / 2 - 15, "duckduckgo.com", TEXT_BODY, T()->fg);
    disc(W - SIDE - 38 - 86, y + h / 2, 38, card_col());
    text_draw(&S, W - SIDE - 38 - 86 - 7, y + h / 2 - 15, "1", TEXT_BODY, T()->fg);
    disc(W - SIDE - 38, y + h / 2, 38, card_col());
    for (int k = -1; k <= 1; k++)
        disc(W - SIDE - 38, y + h / 2 + k * 14, 4, T()->fg);
    gfx_fill_rect(&S, 0, y + h + 10, W * 55 / 100, 4, T()->accent_bg);       /* loading */
    /* the page */
    rr(0, y + h + 14, W, H - (y + h + 14), 0, 0xffffff);
    centred(W / 2, 360, "DuckDuckGo", TEXT_HEADING, 0x1c1c1e);
    rr(60, 440, W - 120, 84, 42, 0xf0f0f3);
    text_draw(&S, 100, 440 + 42 - 15, "Search or type URL", TEXT_BODY, 0x77767b);
    save(file);
}

/* A block of the Blocksmith's script, drawn flat. */
static void blk(int x, int y, int w, uint32_t col, const char *text)
{
    rr(x, y, w, 54, 14, col);
    text_draw(&S, x + 18, y + 27 - text_height(TEXT_SMALL) / 2, text, TEXT_SMALL, 0xffffff);
}
static void blocksmith(const char *file)
{
    topbar("Blocksmith", 1, 0);
    rr(W - SIDE - 168, TOP + 20, 168, 72, 36, T()->accent_bg);
    ctext(W - SIDE - 84, TOP + 56, "Run", TEXT_BOLD, 0xffffff);
    int y = Y0;
    rr(SIDE, y, W - 2 * SIDE, 360, RAD, 0xffffff);                  /* the stage */
    disc(360, y + 180, 46, 0xe5a50a);
    static const char *const t[] = { "Script", "Stage log" };
    tabs(SIDE, y + 360 + 20, W - 2 * SIDE, t, 2, 0);
    y += 360 + 20 + 72 + 20;
    rr(SIDE, y, W - 2 * SIDE, 190, RAD, card_col());
    blk(SIDE + PAD, y + 20, 280, 0xe5a50a, "when Run clicked");
    blk(SIDE + PAD, y + 20 + 58, 400, 0x3584e4, "set x to 100");
    blk(SIDE + PAD, y + 20 + 116, 330, 0x3a944a, "forever");
    /* the palette: a sheet from the bottom, so the script gets the screen the rest of the time */
    int py = H - 380;
    rr(0, py, W, 380, 36, T()->light ? 0xffffff : 0x3a3a40);
    rr(W / 2 - 40, py + 12, 80, 6, 3, track_col());
    static const char *const cats[] = { "Events", "Stage", "Variables", "Control", "Maths", "Sensing" };
    static const uint32_t cc[] = { 0xe5a50a, 0x3584e4, 0xed5b00, 0xe5a50a, 0x3a944a, 0x9141ac };
    int cx = SIDE;
    for (int i = 0; i < 6; i++) {
        int cw = text_width(cats[i], TEXT_SMALL) + 56;
        if (cx + cw > W - SIDE)
            break;
        rr(cx, py + 40, cw, 56, 28, i == 0 ? T()->accent_bg : track_col());
        disc(cx + 24, py + 68, 8, cc[i]);
        text_draw(&S, cx + 42, py + 68 - 13, cats[i], TEXT_SMALL, i == 0 ? 0xffffff : T()->fg);
        cx += cw + 10;
    }
    blk(SIDE, py + 124, 300, 0xe5a50a, "when Run clicked");
    blk(SIDE, py + 124 + 66, 340, 0xe5a50a, "when key pressed");
    blk(SIDE, py + 124 + 132, 340, 0xe5a50a, "when stage clicked");
    save(file);
}

/* A game's menu in the shared frame: the game's own colours and art, the same places for the same things. */
static void game_menu(const char *file, uint32_t top, uint32_t bottom, uint32_t accent, const char *name, const char *tagline)
{
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            px[y * W + x] = gfx_mix(bottom, top, y * 255 / H);
    memcpy(px, status_bar, sizeof(status_bar));
    disc(SIDE + 36, TOP + 64, 36, gfx_mix(0xffffff, bottom, 40));
    arrow_back(SIDE + 36, TOP + 64, 0xffffff);
    disc(W - SIDE - 36, TOP + 64, 36, gfx_mix(0xffffff, bottom, 40));
    sound_g(W - SIDE - 36, TOP + 64, 0xffffff);
    /* the art: the game's own picture, here a stand-in of coloured blocks */
    static const uint32_t cols[] = { 0xe5484d, 0x3584e4, 0xf5c211, 0x57e389, 0xc061cb, 0xff7800 };
    for (int i = 0; i < 12; i++)
        rr(150 + (i % 6) * 70, 270 + (i / 6) * 70 - (i % 3) * 20, 62, 62, 12, cols[(i * 5 + i / 6) % 6]);
    centred(W / 2, 600, name, TEXT_HEADING, 0xffffff);
    centred(W / 2, 654, tagline, TEXT_SMALL, gfx_mix(0xffffff, bottom, 150));
    pill(SIDE + 40, 760, W - 2 * SIDE - 80, 112, "Play", 1);
    rr(SIDE + 40, 760, W - 2 * SIDE - 80, 112, 56, accent);
    ctext(W / 2, 760 + 56, "Play", TEXT_HEADING, 0xffffff);
    centred(W / 2, 904, "Best 1,240", TEXT_BODY, 0xf5c211);
    /* the options in a card, as in Settings */
    rr(SIDE + 24, 980, W - 2 * SIDE - 48, 3 * 84, RAD, gfx_mix(0xffffff, bottom, 28));
    text_draw(&S, SIDE + 24 + PAD, 980 + 42 - 15, "Sound", TEXT_BODY, 0xffffff);
    rr(W - SIDE - 24 - PAD - 96, 980 + 16, 96, 52, 26, accent);
    disc(W - SIDE - 24 - PAD - 26, 980 + 42, 20, 0xffffff);
    gfx_fill_rect(&S, SIDE + 24 + PAD, 980 + 84, W - 2 * SIDE - 48 - 2 * PAD, 1, gfx_mix(0xffffff, bottom, 60));
    text_draw(&S, SIDE + 24 + PAD, 980 + 84 + 42 - 15, "Speed", TEXT_BODY, 0xffffff);
    text_draw(&S, W - SIDE - 24 - PAD - text_width("Normal", TEXT_BODY), 980 + 84 + 42 - 15, "Normal", TEXT_BODY, gfx_mix(0xffffff, bottom, 160));
    gfx_fill_rect(&S, SIDE + 24 + PAD, 980 + 168, W - 2 * SIDE - 48 - 2 * PAD, 1, gfx_mix(0xffffff, bottom, 60));
    text_draw(&S, SIDE + 24 + PAD, 980 + 168 + 42 - 15, "How to play", TEXT_BODY, 0xffffff);
    save(file);
}

static void litesuite(const char *file)
{
    topbar("LiteSuite", 0, 0);
    int y = Y0;
    static const char *const nm[] = { "Document", "Spreadsheet", "Text file" };
    static const uint32_t col[] = { 0x3584e4, 0x3a944a, 0x5e5c64 };
    int tw = (W - 2 * SIDE - 2 * 16) / 3;
    for (int i = 0; i < 3; i++) {
        int x = SIDE + i * (tw + 16);
        rr(x, y, tw, 190, RAD, card_col());
        rr(x + tw / 2 - 34, y + 28, 68, 76, 12, col[i]);
        rr(x + tw / 2 - 18, y + 50, 36, 6, 3, 0xffffff);
        rr(x + tw / 2 - 18, y + 66, 36, 6, 3, 0xffffff);
        rr(x + tw / 2 - 18, y + 82, 24, 6, 3, 0xffffff);
        ctext(x + tw / 2, y + 144, nm[i], TEXT_SMALL, T()->fg);
    }
    y += 190 + 28;
    y = GROUP(y, { R_NAV, "Open from Files", 0, 0 });
    y = caption(y, "Recent");
    GROUP(y, { R_NONE, "Homework plan.docx", 0, "Today, 10:12" }, { R_NONE, "Pocket money.xlsx", 0, "Yesterday" },
             { R_NONE, "Notes.txt", 0, "Mon 30 Nov" });
    save(file);
}

static void connekt(const char *file)
{
    topbar("LiteConnekt", 0, 0);
    int y = Y0;
    rr(SIDE, y, W - 2 * SIDE, 230, RAD, card_col());
    disc(W / 2, y + 80, 44, tint(T()->accent_bg, 35));
    ring(W / 2 - 14, y + 80, 18, 5, T()->accent);
    ring(W / 2 + 14, y + 80, 18, 5, T()->accent);
    centred(W / 2, y + 150, "Not paired", TEXT_BOLD, T()->fg);
    centred(W / 2, y + 188, "Pair with a LiteKern X computer on this Wi-Fi", TEXT_SMALL, dim_col());
    y += 230 + 28;
    pill(SIDE, y, W - 2 * SIDE, 96, "Pair with a computer", 1);
    save(file);
}

/* The light style, for one screen of the new kit. */

/* =========================================================================================
 * Stage 2: the shell
 * ======================================================================================= */
static void shell_home(const char *file, int floating_dock)
{
    /* the real home screen, then the dock changed */
    static unsigned char copy[W * H * 3];
    memcpy(copy, home_raw, sizeof(copy));
    for (int i = 0; i < W * H; i++)
        px[i] = (uint32_t)copy[i * 3] << 16 | (uint32_t)copy[i * 3 + 1] << 8 | copy[i * 3 + 2];
    if (floating_dock) {
        /* hide the old dock and page dots by redrawing the wallpaper's own part: dim it, then a card */
        int dy = 1090, dh = H - dy;
        static unsigned char wp[W * H * 3];
        load_raw("veil", wp);
        blit_raw(wp, W, H, 0, dy, W, dh, 0, dy, W, dh, 0);
        for (int i = 0; i < 2; i++)
            disc(336 + i * 48, 1096, 7, i == 0 ? 0xffffff : gfx_mix(0xffffff, 0x000000, 90));
        rr(SIDE, 1110, W - 2 * SIDE, 150, 44, gfx_mix(0x1c1c1e, 0x000000, 235));
        for (int i = 0; i < 4; i++)
            icon_on(A_FILES + i, 108 + 168 * i - 46, 1138, 92, gfx_mix(0x1c1c1e, 0x000000, 235));
    }
    save(file);
}

static void shell_drawer(const char *file)
{
    screen_bg();
    rr(W / 2 - 40, TOP + 12, 80, 6, 3, track_col());
    text_draw(&S, SIDE + 8, TOP + 40, "All apps", TEXT_HEADING, T()->fg);
    /* a search field: new */
    rr(SIDE, TOP + 112, W - 2 * SIDE, 80, 40, card_col());
    ring(SIDE + 50, TOP + 150, 13, 4, dim_col());
    line(SIDE + 60, TOP + 160, SIDE + 72, TOP + 172, 4, dim_col());
    text_draw(&S, SIDE + 92, TOP + 152 - 15, "Search apps", TEXT_BODY, dim_col());
    int y = TOP + 216;
    y = caption(y, "Recent");
    rr(SIDE, y, W - 2 * SIDE, 130, RAD, card_col());
    for (int i = 0; i < 4; i++)
        icon_on(A_CALC + i * 4 % 16, SIDE + 36 + i * 168, y + 19, 92, card_col());
    y += 130 + 26;
    y = caption(y, "A to Z");
    rr(SIDE, y, W - 2 * SIDE, 4 * 168 + 20, RAD, card_col());
    static const int order[] = { A_BLOCK, A_BRICK, A_BROWSER, A_CALC, A_CAMERA, A_CLOCK, A_FAMILY, A_FILES, A_GALLERY, A_CONNEKT, A_SUITE, A_MELON,
                                 A_MUSIC, A_R3LAY, A_SETTINGS, A_SNAKE };
    for (int i = 0; i < 16; i++) {
        int cx = SIDE + 24 + 168 / 2 * 0 + (i % 4) * 168 + 12, cy = y + 14 + (i / 4) * 158;
        icon_on(order[i], cx + 24, cy, 84, card_col());
        static const char *const lab[16] = { "Blocksmith", "Brickfit", "Browser", "Calculator", "Camera", "Clock", "Family", "Files", "Gallery",
                                              "LiteConnekt", "LiteSuite", "Melon Knife", "Music", "R3lay", "Settings", "Snake" };
        centred(cx + 24 + 42, cy + 92, lab[i], TEXT_SMALL, T()->fg);
    }
    save(file);
}

static void shell_lock(const char *file)
{
    static unsigned char copy[W * H * 3];
    memcpy(copy, lock_raw, sizeof(copy));
    for (int i = 0; i < W * H; i++)
        px[i] = (uint32_t)copy[i * 3] << 16 | (uint32_t)copy[i * 3 + 1] << 8 | copy[i * 3 + 2];
    /* notifications as solid cards under the clock */
    uint32_t cc = gfx_mix(0x2a2a2e, 0x000000, 235);
    int y = 520;
    static const struct { int app; const char *t, *b, *when; } n[] = { { A_CLOCK, "Alarm", "07:30, School", "now" },
        { A_R3LAY, "R3lay", "Sam: are you on later?", "5 min" } };
    for (int i = 0; i < 2; i++) {
        rr(SIDE, y, W - 2 * SIDE, 132, 28, cc);
        icon_on(n[i].app, SIDE + 22, y + 24, 84, cc);
        text_draw(&S, SIDE + 126, y + 26, n[i].t, TEXT_BOLD, 0xffffff);
        text_draw(&S, SIDE + 126, y + 70, n[i].b, TEXT_BODY, 0xc0c0c6);
        text_draw(&S, W - SIDE - 24 - text_width(n[i].when, TEXT_SMALL), y + 30, n[i].when, TEXT_SMALL, 0xa0a0a6);
        y += 132 + 14;
    }
    /* the bottom: a handle and the words */
    save(file);
}

static void qs_tile(int x, int y, int w, int h, int on, const char *label, const char *sub, int glyph)
{
    rr(x, y, w, h, 36, on ? T()->accent_bg : card_col());
    uint32_t f = on ? 0xffffff : T()->fg;
    switch (glyph) {
    case 0: plane_g(x + 56, y + h / 2, f); break;
    case 1: wifi_g(x + 56, y + h / 2, f); break;
    case 2: bt_g(x + 56, y + h / 2, f); break;
    case 3: lock_g(x + 56, y + h / 2, f, on ? T()->accent_bg : card_col()); break;
    case 4: sound_g(x + 56, y + h / 2, f); break;
    case 5: moon_g(x + 56, y + h / 2, f, on ? T()->accent_bg : card_col()); break;
    }
    if (label) {
        text_draw(&S, x + 100, y + h / 2 - (sub ? 32 : 15), label, TEXT_BOLD, f);
        if (sub)
            text_draw(&S, x + 100, y + h / 2 + 4, sub, TEXT_SMALL, on ? 0xe0e8ff : dim_col());
    }
}

static void shell_qs(const char *file)
{
    wallpaper("veil", 0, 0, W, H, 0);               /* the owner kept it see-through: the home screen shows, dimmed */
    for (int i = 0; i < W * H; i++)
        px[i] = gfx_mix(0x000000, px[i], T()->light ? 60 : 170);
    memcpy(px, status_bar, sizeof(status_bar));
    text_draw(&S, SIDE + 8, TOP + 28, "Sunday 6 December", TEXT_HEADING, T()->fg);
    disc(W - SIDE - 36, TOP + 52, 36, card_col());
    sun_g(W - SIDE - 36, TOP + 52, 14, T()->fg);
    int y = TOP + 120;
    /* four round toggles, 2 x 2, and the two sliders */
    int tw = 126;
    rr(SIDE, y, 2 * tw + 14, 2 * 126 + 14 - 6, 36, card_col());
    static const int g[4] = { 0, 1, 2, 3 };
    static const int on[4] = { 0, 1, 0, 0 };
    for (int i = 0; i < 4; i++) {
        int cx = SIDE + 63 + (i % 2) * (tw + 14), cy = y + 66 + (i / 2) * 124;
        disc(cx, cy, 52, on[i] ? T()->accent_bg : T()->light ? 0xe4e4e7 : 0x44444a);
        switch (g[i]) {
        case 0: plane_g(cx, cy, on[i] ? 0xffffff : T()->fg); break;
        case 1: wifi_g(cx, cy, on[i] ? 0xffffff : T()->fg); break;
        case 2: bt_g(cx, cy, T()->fg); break;
        case 3: lock_g(cx, cy, T()->fg, T()->light ? 0xe4e4e7 : 0x44444a); break;
        }
    }
    int sx = SIDE + 2 * tw + 14 + 22, sw = (W - SIDE - sx - 14) / 2, sh = 2 * 126 + 14 - 6;
    for (int i = 0; i < 2; i++) {
        int x = sx + i * (sw + 14);
        rr(x, y, sw, sh, 36, card_col());
        int fill = i == 0 ? 55 : 70;
        rr(x, y + sh - sh * fill / 100, sw, sh * fill / 100, 36, T()->light ? 0xffffff : 0xf2f2f4);
        if (i == 0)
            bright_g(x + sw / 2, y + sh - 52, T()->light ? T()->fg : 0x1c1c1e);
        else
            sound_g(x + sw / 2, y + sh - 52, T()->light ? T()->fg : 0x1c1c1e);
    }
    y += sh + 22;
    qs_tile(SIDE, y, (W - 2 * SIDE - 14) / 2, 120, 0, "Sound", "Tap to change", 4);
    qs_tile(SIDE + (W - 2 * SIDE - 14) / 2 + 14, y, (W - 2 * SIDE - 14) / 2, 120, 1, "Dark Mode", "On", 5);
    y += 120 + 22;
    int q = (W - 2 * SIDE - 3 * 14) / 4;
    for (int i = 0; i < 4; i++) {
        int x = SIDE + i * (q + 14);
        rr(x, y, q, 120, 36, card_col());
        switch (i) {
        case 0: bolt_g(x + q / 2, y + 60, T()->fg); break;
        case 1: timer_g(x + q / 2, y + 60, T()->fg); break;
        case 2: icon_on(A_CALC, x + q / 2 - 28, y + 32, 56, card_col()); break;
        default: shot_g(x + q / 2, y + 60, T()->fg); break;
        }
    }
    y += 120 + 34;
    text_draw(&S, SIDE + 8, y, "Notifications", TEXT_BOLD, T()->fg);
    text_draw(&S, W - SIDE - 8 - text_width("Clear all", TEXT_SMALL), y + 2, "Clear all", TEXT_SMALL, T()->accent);
    y += 50;
    static const struct { int app; const char *t, *b, *when; } n[] = { { A_CLOCK, "Alarm", "07:30, School", "now" },
        { A_R3LAY, "R3lay", "Sam: are you on later?", "5 min" } };
    for (int i = 0; i < 2; i++) {
        rr(SIDE, y, W - 2 * SIDE, 132, 28, card_col());
        icon_on(n[i].app, SIDE + 22, y + 24, 84, card_col());
        text_draw(&S, SIDE + 126, y + 26, n[i].t, TEXT_BOLD, T()->fg);
        text_draw(&S, SIDE + 126, y + 70, n[i].b, TEXT_BODY, dim_col());
        text_draw(&S, W - SIDE - 24 - text_width(n[i].when, TEXT_SMALL), y + 30, n[i].when, TEXT_SMALL, dim_col());
        y += 132 + 14;
    }
    rr(W / 2 - 70, H - 36, 140, 8, 4, track_col());
    save(file);
}

static void shell_switcher(const char *file)
{
    /* the home screen, darkened, with cards: a carousel, the front one in the middle */
    static unsigned char copy[W * H * 3];
    memcpy(copy, home_raw, sizeof(copy));
    (void)copy;
    wallpaper("veil", 0, 0, W, H, 0);
    for (int i = 0; i < W * H; i++)
        px[i] = gfx_mix(0x000000, px[i], 150);
    memcpy(px, status_bar, sizeof(status_bar));
    text_draw(&S, SIDE + 8, TOP + 28, "Recent apps", TEXT_HEADING, 0xffffff);
    int cw = 400, cy = 250;
    /* the cards either side peek in */
    thumb("calculator", (W - cw) / 2 - cw - 16, cy, cw, 28);
    thumb("settings", (W + cw) / 2 + 16, cy, cw, 28);
    thumb("files", (W - cw) / 2, cy, cw, 28);
    icon_on(A_FILES, (W - cw) / 2, cy - 74, 56, 0x000000);
    text_draw(&S, (W - cw) / 2 + 70, cy - 74 + 14, "Files", TEXT_BOLD, 0xffffff);
    /* swipe a card up to close it: a hint */
    centred(W / 2, cy + cw * H / W + 24, "Swipe a card up to close it", TEXT_SMALL, 0xc0c0c6);
    pill(W / 2 - 130, H - 150, 260, 84, "Close all", 0);
    rr(W / 2 - 130, H - 150, 260, 84, 42, gfx_mix(0xffffff, 0x000000, 40));
    ctext(W / 2, H - 150 + 42, "Close all", TEXT_BOLD, 0xffffff);
    save(file);
}

/* One screen of the new kit in the light style, to show the two go together. */
static void light_clock(const char *file)
{
    clock_alarm(file);
}

int main(int argc, char **argv)
{
    if (argc != 4)
        return 2;
    in_dir = argv[1];
    out_dir = argv[2];
    FILE *f = fopen(argv[3], "rb");         /* the status bar, from a real screenshot */
    if (f) {
        for (int i = 0; i < W * TOP; i++) {
            int r = fgetc(f), g = fgetc(f), b = fgetc(f);
            status_bar[i] = (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b;
        }
        fclose(f);
    }
    load_raw("shell-home", home_raw);
    load_raw("shell-lock", lock_raw);
    theme_set(0, 0);
    calculator("a01-calculator");
    clock_alarm("a02-clock");
    gallery("a03-gallery");
    camera("a04-camera");
    music("a05-music");
    weather("a06-weather");
    taskmgr("a07-taskmgr");
    browser("a08-browser");
    blocksmith("a09-blocksmith");
    if (0) game_menu("a10-game-brickfit", 0x0e2a2c, 0x04181a, 0x2fa56a, "BRICKFIT", "Fit the blocks. Clear rows and columns.");
    if (0) game_menu("a11-game-stackfall", 0x1a1650, 0x070722, 0x7c5cff, "STACKFALL", "Drag to move. Tap to turn.");
    litesuite("a12-litesuite");
    connekt("a13-connekt");
    shell_home("s01-home", 1);
    shell_drawer("s02-drawer");
    shell_lock("s03-lock");
    shell_qs("s04-controlcentre");
    shell_switcher("s05-switcher");
    theme_set(1, 0);
    light_clock("a02b-clock-light");
    calculator("a01b-calculator-light");
    shell_qs("s04b-controlcentre-light");
    return 0;
}

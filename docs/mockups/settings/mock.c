/* Mockups for docs/SETTINGS-PLAN.md: pictures of the proposed Settings screens, drawn with
 * the phone's own gfx, font and theme code. Not part of the build, and not app code.
 * Run: python3 docs/mockups/settings/render.py (in WSL) */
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
static const char *wp_dir, *out_dir;
static uint32_t status_bar[W * TOP];

static const struct theme *T(void) { return theme_get(); }
static uint32_t bg(void) { return T()->light ? 0xf0f0f3 : T()->window_bg; }
static uint32_t card_col(void) { return T()->light ? 0xffffff : 0x323237; }

/* --- anti-aliased arcs and discs, for the icons ------------------------------------- */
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
static void line(int x0, int y0, int x1, int y1, int w, uint32_t col) { gfx_thick_line(&S, x0, y0, x1, y1, w, col); }
static void rr(int x, int y, int w, int h, int r, uint32_t col) { gfx_fill_round_rect(&S, x, y, w, h, r, col); }

enum icon { I_NONE, I_WIFI, I_DISPLAY, I_LOCK, I_BATTERY, I_CLOCK, I_INFO, I_PICTURE };
static const uint32_t icon_col[] = { 0, 0x3584e4, 0xe5a50a, 0x9141ac, 0x3a944a, 0xed5b00, 0x5e5c64, 0x2190a4 };

static void glyph(enum icon i, int cx, int cy, uint32_t f, uint32_t back)
{
    switch (i) {
    case I_WIFI:
        shape(cx, cy + 12, 22, 26, 1, f);
        shape(cx, cy + 12, 12, 16, 1, f);
        disc(cx, cy + 10, 4, f);
        break;
    case I_DISPLAY:
        disc(cx, cy, 9, f);
        for (int k = 0; k < 8; k++) {
            static const int d[8][2] = { { 10, 0 }, { 7, 7 }, { 0, 10 }, { -7, 7 }, { -10, 0 }, { -7, -7 }, { 0, -10 }, { 7, -7 } };
            line(cx + d[k][0] * 15 / 10, cy + d[k][1] * 15 / 10, cx + d[k][0] * 19 / 10, cy + d[k][1] * 19 / 10, 4, f);
        }
        break;
    case I_LOCK:
        shape(cx, cy - 6, 7, 11, 0, f);
        rr(cx - 12, cy - 6, 24, 8, 0, back);
        line(cx - 9, cy - 6, cx - 9, cy, 4, f);
        line(cx + 9, cy - 6, cx + 9, cy, 4, f);
        rr(cx - 15, cy - 1, 30, 20, 5, f);
        break;
    case I_BATTERY:
        rr(cx - 11, cy - 15, 22, 33, 5, f);
        rr(cx - 5, cy - 20, 10, 7, 2, f);
        break;
    case I_CLOCK:
        shape(cx, cy, 15, 19, 0, f);
        line(cx, cy - 9, cx, cy, 4, f);
        line(cx, cy, cx + 8, cy + 4, 4, f);
        break;
    case I_INFO:
        rr(cx - 12, cy - 19, 24, 38, 6, f);
        rr(cx - 8, cy - 13, 16, 24, 2, back);
        break;
    case I_PICTURE:
        rr(cx - 19, cy - 15, 38, 30, 5, f);
        disc(cx - 8, cy - 5, 4, back);
        line(cx - 13, cy + 9, cx + 1, cy - 1, 4, back);
        line(cx + 1, cy - 1, cx + 13, cy + 9, 4, back);
        break;
    default:
        break;
    }
}

/* --- the kit --------------------------------------------------------------------------- */
static void screen(const char *title, int back)
{
    gfx_fill_rect(&S, 0, 0, W, H, bg());
    memcpy(px, status_bar, sizeof(status_bar));
    int x = SIDE + 8;
    if (back) {
        int cx = SIDE + 36, cy = TOP + BAR / 2;
        disc(cx, cy, 36, T()->light ? 0xdededf : 0x3c3c41);
        line(cx + 5, cy - 12, cx - 7, cy, 5, T()->fg);
        line(cx - 7, cy, cx + 5, cy + 12, 5, T()->fg);
        x = SIDE + 96;
    }
    text_draw(&S, x, TOP + (BAR - text_height(TEXT_HEADING)) / 2, title, TEXT_HEADING, T()->fg);
}

static int caption(int y, const char *s)
{
    text_draw(&S, SIDE + PAD, y, s, TEXT_SMALL, T()->fg_dim);
    return y + text_height(TEXT_SMALL) + 10;
}

static int footnote(int y, const char *s)
{
    text_draw(&S, SIDE + PAD, y - 12, s, TEXT_SMALL, T()->fg_dim);
    return y + text_height(TEXT_SMALL) + 8;
}

enum kind { R_NAV, R_VALUE, R_SWITCH_ON, R_SWITCH_OFF, R_CHECK, R_UNCHECKED, R_ACTION, R_DANGER, R_NET };
struct row {
    enum kind kind;
    const char *label, *value, *sub;
    enum icon icon;
    int signal, locked;         /* R_NET */
};

static void chevron(int x, int cy)
{
    line(x - 10, cy - 10, x, cy, 4, T()->fg_dim);
    line(x, cy, x - 10, cy + 10, 4, T()->fg_dim);
}

static void toggle(int right, int cy, int on)
{
    int sw = 96, sh = 52, x = right - sw, y = cy - sh / 2;
    rr(x, y, sw, sh, sh / 2, on ? T()->accent_bg : T()->light ? 0xd4d4d6 : 0x55555a);
    disc(on ? x + sw - sh / 2 : x + sh / 2, cy, sh / 2 - 6, 0xffffff);
}

static void signal_bars(int x, int cy, int level)
{
    for (int i = 0; i < 4; i++)
        rr(x + i * 10, cy + 14 - 8 - i * 7, 6, 8 + i * 7, 2, i < level ? T()->fg : gfx_mix(T()->fg, card_col(), 55));
}

static int row_height(const struct row *r) { return r->sub ? 112 : ROW; }

/* A card of rows at y: returns where the next thing starts. */
static int group(int y, const struct row *r, int n)
{
    int w = W - 2 * SIDE, h = 0;
    for (int i = 0; i < n; i++)
        h += row_height(&r[i]);
    rr(SIDE, y, w, h, RAD, card_col());
    int ry = y;
    for (int i = 0; i < n; i++, r++) {
        int rh = row_height(r), cy = ry + rh / 2, x = SIDE + PAD, right = SIDE + w - PAD;
        if (r->icon) {
            rr(x, cy - 30, 60, 60, 16, icon_col[r->icon]);
            glyph(r->icon, x + 30, cy, 0xffffff, icon_col[r->icon]);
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
            line(right - 30, cy, right - 20, cy + 11, 5, T()->accent);
            line(right - 20, cy + 11, right - 2, cy - 12, 5, T()->accent);
        } else if (r->kind == R_NET) {
            signal_bars(right - 36, cy, r->signal);
            if (r->locked)
                glyph(I_LOCK, right - 80, cy, T()->fg_dim, card_col());
        }
        if (r->sub) {
            text_draw(&S, x, cy - 40, r->label, TEXT_BODY, col);
            text_draw(&S, x, cy + 4, r->sub, TEXT_SMALL, T()->fg_dim);
        } else {
            text_draw(&S, x, cy - text_height(TEXT_BODY) / 2, r->label, TEXT_BODY, col);
        }
        if (r->value && (r->kind == R_NAV || r->kind == R_VALUE))
            text_draw(&S, vr - text_width(r->value, TEXT_BODY), cy - text_height(TEXT_BODY) / 2, r->value, TEXT_BODY,
                      T()->fg_dim);
        ry += rh;
    }
    return y + h + 28;
}
#define GROUP(y, ...) group(y, (const struct row[]){ __VA_ARGS__ }, \
                            (int)(sizeof((const struct row[]){ __VA_ARGS__ }) / sizeof(struct row)))

static void slider_track(int x, int cy, int w, int pct)
{
    rr(x, cy - 7, w, 14, 7, T()->light ? 0xd4d4d6 : 0x55555a);
    rr(x, cy - 7, w * pct / 100 + 7, 14, 7, T()->accent_bg);
    if (T()->light)
        disc(x + w * pct / 100, cy, 26, 0xb5b5ba);
    disc(x + w * pct / 100, cy, 24, 0xffffff);
}

static void segmented(int y, const char *const *names, int n, int on)
{
    int w = W - 2 * SIDE;
    rr(SIDE, y, w, 72, 36, card_col());
    for (int i = 0; i < n; i++) {
        int x = SIDE + 6 + i * (w - 12) / n, cw = (w - 12) / n;
        if (i == on)
            rr(x, y + 6, cw, 60, 30, T()->accent_bg);
        text_draw(&S, x + (cw - text_width(names[i], TEXT_BODY)) / 2, y + 36 - text_height(TEXT_BODY) / 2, names[i],
                  TEXT_BODY, i == on ? 0xffffff : T()->fg);
    }
}

/* A wallpaper (720x1280 raw RGB) scaled into r, with rounded corners. */
static void wallpaper(const char *name, int x, int y, int w, int h, int r, uint32_t outside)
{
    static unsigned char raw[720 * 1280 * 3];
    char path[512];
    snprintf(path, sizeof(path), "%s/%s.rgb", wp_dir, name);
    FILE *f = fopen(path, "rb");
    if (!f || fread(raw, 1, sizeof(raw), f) != sizeof(raw)) {
        fprintf(stderr, "no wallpaper %s\n", path);
        exit(1);
    }
    fclose(f);
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) {
            int x0 = i * 720 / w, x1 = (i + 1) * 720 / w, y0 = j * 1280 / h, y1 = (j + 1) * 1280 / h, R = 0, G = 0, B = 0, n = 0;
            for (int v = y0; v < y1; v++)
                for (int u = x0; u < x1; u++, n++) {
                    const unsigned char *p = raw + (v * 720 + u) * 3;
                    R += p[0], G += p[1], B += p[2];
                }
            px[(y + j) * W + x + i] = (uint32_t)(R / n) << 16 | (uint32_t)(G / n) << 8 | (uint32_t)(B / n);
        }
    gfx_round_corners(&S, x, y, w, h, r, outside);
}

static void centred(int cx, int y, const char *s, enum text_style st, uint32_t col)
{
    text_draw(&S, cx - text_width(s, st) / 2, y, s, st, col);
}

static void lock_picture(const char *wp, int x, int y, int w, int h, uint32_t outside)
{
    wallpaper(wp, x, y, w, h, 24, outside);
    centred(x + w / 2, y + h / 8, "21:46", TEXT_LARGE, 0xffffff);
    centred(x + w / 2, y + h / 8 + 74, "Mon 30 November", TEXT_SMALL, 0xffffff);
}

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

/* --- the screens ------------------------------------------------------------------------- */
#define Y0 (TOP + BAR + 4)

static void home(int icons, const char *file)
{
#define IC(i) .icon = icons ? i : I_NONE
    screen("Settings", 0);
    int y = Y0;
    y = GROUP(y, { R_NAV, "Wi-Fi", "HomeNet", 0, IC(I_WIFI) });
    y = GROUP(y, { R_NAV, "Display", "Dark", 0, IC(I_DISPLAY) },
                 { R_NAV, "Wallpaper", "Veil", 0, IC(I_PICTURE) },
                 { R_NAV, "Lock Screen", "PIN", 0, IC(I_LOCK) });
    y = GROUP(y, { R_NAV, "Battery", "72%", 0, IC(I_BATTERY) },
                 { R_NAV, "Date and Time", "London", 0, IC(I_CLOCK) });
    GROUP(y, { R_NAV, "About Phone", "Galaxy A5", 0, IC(I_INFO) });
    save(file);
#undef IC
}

static void wifi(void)
{
    screen("Wi-Fi", 1);
    int y = Y0;
    y = GROUP(y, { R_SWITCH_ON, "Wi-Fi", 0, 0 });
    y = caption(y, "Connected");
    y = GROUP(y, { R_NET, "HomeNet", 0, "192.168.1.24, signal excellent", .signal = 4, .locked = 1 });
    y = caption(y, "Other networks");
    y = GROUP(y, { R_NET, "Kitchen Speaker", 0, "Saved", .signal = 3, .locked = 1 },
                 { R_NET, "BT-7XK2", 0, "Secured", .signal = 3, .locked = 1 },
                 { R_NET, "SKY4F1A9", 0, "Secured", .signal = 2, .locked = 1 },
                 { R_NET, "Cafe Guest", 0, "Open", .signal = 1 });
    y = GROUP(y, { R_ACTION, "Look for networks again", 0, 0 });
    footnote(y, "Tap a saved network to connect or forget it.");
    save("02-wifi");
}

static void wifi_sheet(void)
{
    wifi();
    gfx_darken(&S, 0, TOP, W, H - TOP, 130);
    int y = H - 480;
    rr(0, y, W, 520, 40, T()->light ? 0xf0f0f3 : 0x2a2a2f);
    rr(W / 2 - 40, y + 16, 80, 8, 4, T()->fg_dim);
    centred(W / 2, y + 48, "HomeNet", TEXT_HEADING, T()->fg);
    centred(W / 2, y + 104, "Connected, signal excellent", TEXT_SMALL, T()->fg_dim);
    int g = GROUP(y + 164, { R_VALUE, "IP address", "192.168.1.24", 0 }, { R_DANGER, "Forget This Network", 0, 0 });
    GROUP(g, { R_ACTION, "Close", 0, 0 });
    save("03-wifi-sheet");
}

static void display(const char *file)
{
    screen("Display", 1);
    int y = Y0;
    y = caption(y, "Brightness");
    rr(SIDE, y, W - 2 * SIDE, 120, RAD, card_col());
    glyph(I_DISPLAY, SIDE + 48, y + 60, T()->fg_dim, card_col());
    slider_track(SIDE + 112, y + 60, 420, 60);
    text_draw(&S, W - SIDE - PAD - text_width("60%", TEXT_BODY), y + 60 - text_height(TEXT_BODY) / 2, "60%", TEXT_BODY,
              T()->fg_dim);
    y += 148;
    y = caption(y, "Style");
    rr(SIDE, y, W - 2 * SIDE, 292, RAD, card_col());
    for (int i = 0; i < 2; i++) {
        int x = SIDE + 40 + i * 316, cw = 276, ch = 164, on = (i == (int)T()->light);
        if (on)
            rr(x - 6, y + 22, cw + 12, ch + 12, 22, T()->accent_bg);
        rr(x, y + 28, cw, ch, 16, i ? 0xfafafb : 0x222226);
        rr(x + 20, y + 52, cw - 40, 74, 10, i ? 0xe2e2e6 : 0x39393e);
        rr(x + cw - 110, y + 144, 90, 28, 14, T()->accent_bg);
        centred(x + cw / 2, y + 208, i ? "Light" : "Dark", TEXT_BODY, on ? T()->fg : T()->fg_dim);
    }
    gfx_fill_rect(&S, SIDE + PAD, y + 258, W - 2 * SIDE - PAD, 1, T()->light ? 0xe4e4e7 : 0x44444a);
    y += 292 - 34;
    /* the accent dots share the Style card */
    rr(SIDE, y + 6, W - 2 * SIDE, 118, RAD, card_col());
    gfx_fill_rect(&S, SIDE, y + 6, W - 2 * SIDE, RAD, card_col());
    gfx_fill_rect(&S, SIDE + PAD, y + 6, W - 2 * SIDE - PAD, 1, T()->light ? 0xe4e4e7 : 0x44444a);
    for (int i = 0; i < THEME_ACCENTS; i++) {
        uint32_t c;
        theme_accent(i, &c);
        int cx = SIDE + 72 + i * 106, cy = y + 66;
        if (i == theme_accent_index()) {
            disc(cx, cy, 36, c);
            disc(cx, cy, 31, card_col());
        }
        disc(cx, cy, 26, c);
    }
    y += 152;
    y = GROUP(y, { R_NAV, "Auto-Lock", "5 min", 0 });
    y = GROUP(y, { R_ACTION, "Reset Screen", 0, "If the colours look wrong" });
    save(file);
}

static void autolock(void)
{
    screen("Auto-Lock", 1);
    int y = Y0;
    y = GROUP(y, { R_UNCHECKED, "Off", 0, 0 }, { R_UNCHECKED, "1 minute", 0, 0 }, { R_UNCHECKED, "2 minutes", 0, 0 },
                 { R_CHECK, "5 minutes", 0, 0 }, { R_UNCHECKED, "10 minutes", 0, 0 }, { R_UNCHECKED, "30 minutes", 0, 0 });
    footnote(y, "Left alone this long, the phone locks itself.");
    save("05-auto-lock");
}

static void wallpapers(void)
{
    static const char *const files[] = { "veil", "lumen", "halo", "ember", "aurora", "dusk" };
    static const char *const names[] = { "Veil", "Lumen", "Halo", "Ember", "Aurora", "Dusk" };
    screen("Wallpaper", 1);
    static const char *const tabs[] = { "Home screen", "Lock screen" };
    segmented(Y0, tabs, 2, 0);
    int tw = 208, th = 370, gap = (W - 2 * SIDE - 3 * tw) / 2, y = Y0 + 104;
    for (int i = 0; i < 6; i++) {
        int x = SIDE + i % 3 * (tw + gap), ty = y + i / 3 * (th + 72);
        if (!i)
            rr(x - 7, ty - 7, tw + 14, th + 14, 29, T()->accent_bg);
        wallpaper(files[i], x, ty, tw, th, 22, i ? bg() : T()->accent_bg);
        centred(x + tw / 2, ty + th + 14, names[i], TEXT_SMALL, i ? T()->fg_dim : T()->fg);
    }
    centred(W / 2, H - 52, "Scroll for Crossing, Drift and None", TEXT_SMALL, T()->fg_dim);
    save("06-wallpaper");
}

static void lock_page(void)
{
    screen("Lock Screen", 1);
    int y = Y0;
    lock_picture("veil", (W - 250) / 2, y, 250, 444, bg());
    y += 472;
    y = GROUP(y, { R_NAV, "Clock Style", "Bold", 0 }, { R_SWITCH_ON, "24-Hour Clock", 0, 0 },
                 { R_NAV, "Wallpaper", "Home screen's", 0 });
    y = GROUP(y, { R_NAV, "Change PIN", 0, 0 }, { R_DANGER, "Remove PIN", 0, 0 });
    GROUP(y, { R_ACTION, "Lock Now", 0, 0 });
    save("07-lock-screen");
}

static void clock_editor(void)
{
    screen("Clock Style", 1);
    int text_x = W - SIDE - PAD - text_width("Reset", TEXT_BODY);
    text_draw(&S, text_x, TOP + (BAR - text_height(TEXT_BODY)) / 2, "Reset", TEXT_BODY, T()->accent);
    lock_picture("veil", (W - 360) / 2, Y0, 360, 640, bg());
    centred(W / 2, Y0 + 656, "Drag the clock to move it", TEXT_SMALL, T()->fg_dim);
    static const char *const tabs[] = { "Font", "Style", "Adjust" };
    segmented(Y0 + 712, tabs, 3, 0);
    static const char *const fonts[] = { "Bold", "Light", "Thin", "Condensed", "Mono", "Serif", "Slim" };
    rr(SIDE, Y0 + 808, W - 2 * SIDE, 280, RAD, card_col());
    for (int i = 0; i < 7; i++) {
        int cw = (W - 2 * SIDE - 48 - 2 * 14) / 3, x = SIDE + 24 + i % 3 * (cw + 14), y = Y0 + 826 + i / 3 * 86;
        rr(x, y, cw, 72, 18, !i ? T()->accent_bg : T()->light ? 0xe8e8eb : 0x44444a);
        centred(x + cw / 2, y + 36 - text_height(TEXT_BODY) / 2, fonts[i], TEXT_BODY, !i ? 0xffffff : T()->fg);
    }
    save("08-clock-style");
}

static void battery(void)
{
    screen("Battery", 1);
    int y = Y0;
    rr(SIDE, y, W - 2 * SIDE, 320, RAD, card_col());
    centred(W / 2, y + 48, "72%", TEXT_LARGE, T()->fg);
    centred(W / 2, y + 136, "On battery", TEXT_BODY, T()->fg_dim);
    rr(SIDE + 48, y + 216, W - 2 * SIDE - 96, 48, 18, T()->light ? 0xe2e2e6 : 0x47474d);
    rr(SIDE + 48, y + 216, (W - 2 * SIDE - 96) * 72 / 100, 48, 18, 0x3a944a);
    y += 348;
    y = GROUP(y, { R_VALUE, "Empty in", "5 h 40 min", 0 });
    footnote(y, "The bar turns red at 10%.");
    save("09-battery");
}

static void date_time(void)
{
    screen("Date and Time", 1);
    int y = Y0;
    rr(SIDE, y, W - 2 * SIDE, 200, RAD, card_col());
    centred(W / 2, y + 36, "21:46", TEXT_LARGE, T()->fg);
    centred(W / 2, y + 128, "Monday 30 November, London", TEXT_SMALL, T()->fg_dim);
    y += 228;
    y = caption(y, "Time zone");
    GROUP(y, { R_CHECK, "London", 0, 0 }, { R_UNCHECKED, "Dublin", 0, 0 }, { R_UNCHECKED, "Lisbon", 0, 0 },
             { R_UNCHECKED, "Paris, Brussels", 0, 0 }, { R_UNCHECKED, "Berlin, Amsterdam", 0, 0 },
             { R_UNCHECKED, "Madrid, Rome", 0, 0 }, { R_UNCHECKED, "Warsaw, Prague", 0, 0 },
             { R_UNCHECKED, "Athens, Helsinki", 0, 0 });
    save("10-date-time");
}

static void about(void)
{
    screen("About Phone", 1);
    int y = Y0;
    rr(SIDE, y, W - 2 * SIDE, 236, RAD, card_col());
    rr(SIDE + 36, y + 24, 96, 188, 18, 0xc9ccd1);
    rr(SIDE + 39, y + 27, 90, 182, 16, 0x17181c);
    wallpaper("veil", SIDE + 46, y + 50, 76, 132, 2, 0x17181c);
    rr(SIDE + 68, y + 191, 32, 10, 5, 0x3e4046);
    text_draw(&S, SIDE + 170, y + 54, "Galaxy A5", TEXT_HEADING, T()->fg);
    text_draw(&S, SIDE + 170, y + 112, "LiteKern Go 1.2, build 341", TEXT_SMALL, T()->fg_dim);
    text_draw(&S, SIDE + 170, y + 158, "Rename", TEXT_BODY, T()->accent);
    y += 264;
    y = caption(y, "This phone");
    y = GROUP(y, { R_VALUE, "Model", "SM-A500FU", 0 }, { R_VALUE, "Processor", "Snapdragon 410", 0 },
                 { R_VALUE, "Graphics", "Adreno 306", 0 }, { R_VALUE, "Display", "720 x 1280", 0 },
                 { R_VALUE, "Memory", "412 of 1900 MB", 0 }, { R_VALUE, "Storage", "1500 MB free", 0 });
    y = caption(y, "Software");
    GROUP(y, { R_VALUE, "LiteKern Go", "1.2 (Build 341)", 0 }, { R_VALUE, "Linux", "6.12.1-msm8916", 0 });
    save("11-about");
}

static void about_bottom(void)
{
    static const char *const credits[] = { "Made for my brother, from scratch, by hand.",
        "Built on Linux, lk2nd (msm8916-mainline),", "Buildroot, libcurl and OpenSSL. Type in",
        "Ubuntu Sans and DejaVu Serif. Camera", "registers from NVIDIA's Tegra driver." };
    screen("About Phone", 1);
    int y = Y0;
    y = GROUP(y, { R_VALUE, "Started by", "lk2nd, then our init", 0 }, { R_VALUE, "Up for", "2 h 14 min", 0 });
    y = caption(y, "Right now");
    y = GROUP(y, { R_VALUE, "Wi-Fi", "HomeNet", 0 }, { R_VALUE, "IP address", "192.168.1.24", 0 },
                 { R_VALUE, "Battery", "72%", 0 });
    y = GROUP(y, { R_ACTION, "Run Setup Again", 0, "Nothing is reset" });
    y = caption(y, "Credits");
    rr(SIDE, y, W - 2 * SIDE, 5 * 40 + 40, RAD, card_col());
    for (int i = 0; i < 5; i++)
        text_draw(&S, SIDE + PAD, y + 20 + i * 40, credits[i], TEXT_SMALL, T()->fg_dim);
    save("11b-about-bottom");
}

int main(int argc, char **argv)
{
    if (argc != 4)
        return 2;
    wp_dir = argv[1];
    out_dir = argv[2];
    FILE *f = fopen(argv[3], "rb");         /* the status bar, from a real screenshot */
    if (f) {
        for (int i = 0; i < W * TOP; i++) {
            int r = fgetc(f), g = fgetc(f), b = fgetc(f);
            status_bar[i] = (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b;
        }
        fclose(f);
    }
    theme_set(0, 0);
    home(1, "01-home");
    home(0, "01b-home-plain");
    wifi_sheet();
    wifi();
    display("04-display");
    autolock();
    wallpapers();
    lock_page();
    clock_editor();
    battery();
    date_time();
    about();
    about_bottom();
    theme_set(1, 0);
    home(1, "12-home-light");
    display("13-display-light");
    return 0;
}

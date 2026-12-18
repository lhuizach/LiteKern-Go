/* LiteKern Go — Settings, reworked for the phone's portrait screen.
 *
 * It opens on a list of pages, each with what it's set to now: Wi-Fi
 * (network.c), Display, Lock Screen, Battery and Date and Time (system.c)
 * and About Phone. A tap opens one; the top bar's back button (ui.c), or the
 * phone's Back key, goes up a level. Auto-Lock is a page under Display, Clock
 * Style (clockedit.c) one under Lock Screen. Every page is made of the kit's
 * cards and rows (docs/SETTINGS-PLAN.md).
 *
 * Display: the brightness, the style (dark or light, as two little window
 * previews), the accent colour, the auto-lock's page (idle that long, it locks
 * and goes dark) and Reset Screen.
 * Wallpaper: tall previews of the wallpapers in the ramdisk, with a tab for the
 * home screen's and one for the lock screen's. It's opened from the list, or
 * from Lock Screen (then on its tab, and Back goes there).
 * Lock Screen: a live picture of it, its clock, its wallpaper's page, the PIN
 * (pin.c) and Lock Now. A tap applies it at once: the kernel redraws the shell,
 * sends every window K86_EVENT_THEME, and saves it (kernel/settings.h).
 * The Users page (users.c) is kept but hidden: the
 * phone has one user (UI-PLAN.md). Actions are logged ("user: settings:
 * ...") for the tests. */
#include <stdio.h>
#include "kernel/string.h"
#include "kernel/text.h"
#include "kernel/theme.h"
#include "kernel/timezones.h"
#include "kernel/widget.h"
#include "sdk/kern86.h"
#include "apps/settings/network.h"
#include "apps/settings/about.h"
#include "apps/settings/clockedit.h"
#include "apps/settings/pin.h"
#include "apps/settings/system.h"
#include "sdk/ui.h"

#define THUMB_W 208                     /* a wallpaper's preview, as the build packs them */
#define THUMB_H 370
#define TILE_GAP 24
#define TABS_H 72
#define DOT_R 26
#define BRIGHT_H 120                    /* the brightness slider's card */
#define STYLE_H 384                     /* the styles and the accents' card */
#define PREVIEW_W 250                   /* the picture of the lock screen */
#define PREVIEW_H 444

enum page { P_HOME, P_WIFI, P_DISPLAY, P_WALLPAPER, P_LOCK, P_BATTERY, P_TIME, P_ABOUT, P_AUTOLOCK, P_KEYLIGHT, P_ICONS, NPAGES };
static const char *const titles[NPAGES] = { "Settings", "Wi-Fi", "Display", "Wallpaper", "Lock Screen",
                                            "Battery", "Date and Time", "About Phone", "Auto-Lock", "Key Lights",
                                            "App Icons" };
static const char *const names[NPAGES] = { "home", "wifi", "display", "wallpaper", "lock", "battery", "time",
                                           "about", "autolock", "keylights", "icons" };
/* Where Back goes: the main list, unless set here. Wallpaper's is set as it's opened. */
static enum page parents[NPAGES] = { [P_AUTOLOCK] = P_DISPLAY, [P_KEYLIGHT] = P_DISPLAY,
                                     [P_ICONS] = P_DISPLAY };
static int wall_for_lock;               /* Wallpaper's tab: the lock screen's */
#define NHOME P_ABOUT                   /* the list's pages: P_WIFI to P_ABOUT */

static struct k86_window win;
static struct gfx_surface whole;         /* the window */
static struct gfx_surface canvas;       /* under the top bar: what the pages draw on */
static struct k86_appearance app;
static struct k86_lock lock;
static struct k86_machine machine;
static struct k86_users users;
static enum page page;
static uint32_t thumbs[K86_MAX_WALLPAPERS][THUMB_W * THUMB_H];
static int have_thumb[K86_MAX_WALLPAPERS];
static int thumbs_style = -1;           /* the style they were read in (-1: not read) */

static int has_pin(void)
{
    return users.current >= 0 && users.user[users.current].has_password;
}

static void copy(char *dst, const char *src, int size)
{
    int n = 0;
    for (; src[n] && n < size - 1; n++)
        dst[n] = src[n];
    dst[n] = '\0';
}

/* --- the list of pages ------------------------------------------------------------------- */

static struct ui_list menu;             /* the main list's rows, or Auto-Lock's */
static char details[NHOME][64];

/* A wallpaper's setting, as words: "Veil", "None", "Picture" (an app gave it) or, for
 * the lock screen, "Home screen's". */
static void wallpaper_words(char *out, const char *w)
{
    copy(out, !w[0] || !strcmp(w, "none") ? "None" : !strcmp(w, "desktop") ? "Home screen's"
              : !strcmp(w, "Custom") ? "Picture" : w, 48);
    if (out[0] >= 'a' && out[0] <= 'z')
        out[0] = (char)(out[0] - 32);
}

/* What each page is set to now, beside its name. */
static void home_details(void)
{
    struct k86_net net;
    memset(&net, 0, sizeof(net));
    k86_net_status(&net);
    copy(details[P_WIFI - 1], net.wifi == K86_NET_UP && net.ssid[0] ? net.ssid
                              : net.wifi == K86_NET_NONE ? "None on this phone"
                              : net.wifi == K86_NET_OFF ? "Off" : "Not connected", 64);
    copy(details[P_DISPLAY - 1], app.style ? "Light" : "Dark", 64);
    wallpaper_words(details[P_WALLPAPER - 1], app.wallpaper);
    copy(details[P_LOCK - 1], has_pin() ? "PIN" : "Swipe", 64);
    char b[64];
    system_battery_lines(&machine, details[P_BATTERY - 1], b, 64);
    for (char *c = details[P_BATTERY - 1]; *c && machine.charging == K86_BATTERY_DISCHARGING; c++)
        if (*c == ',')
            *c = '\0';                     /* just how full, unless it's on the charger */
    if (machine.battery < 0)
        copy(details[P_BATTERY - 1], "No battery", 64);
    copy(details[P_TIME - 1], machine.timezone >= 0 ? lkx_zones[machine.timezone].name : "The phone's own clock", 64);
    copy(details[P_ABOUT - 1], about_phone_name(), 64);
}

static const int saver_s[] = { 0, 60, 120, 300, 600, 1800 };
static const char *const saver_label[] = { "Off", "1 min", "2 min", "5 min", "10 min", "30 min" };
static const char *const saver_choice[] = { "Off", "1 minute", "2 minutes", "5 minutes", "10 minutes",
                                            "30 minutes" };
#define NSAVER 6

/* The lights behind Back and Recents, in the order the phone's modes are numbered. */
static const char *const keylight_label[] = { "Off", "On", "When touched" };
static const char *const keylight_choice[] = { "Always off", "Always on", "On when you touch them, off after 2 s" };
#define NKEYLIGHT 3

static int kit_page(void)
{
    return page == P_HOME || page == P_AUTOLOCK || page == P_KEYLIGHT || page == P_ICONS;
}

static void menu_build(void)
{
    static const enum ui_icon icons[NHOME] = { UI_ICON_WIFI, UI_ICON_DISPLAY, UI_ICON_PICTURE, UI_ICON_LOCK,
                                               UI_ICON_BATTERY, UI_ICON_CLOCK, UI_ICON_PHONE };
    ui_clear(&menu, canvas.w);
    if (page == P_ICONS) {
        static struct k86_iconpack ip;
        static uint32_t face[K86_ICONPACKS][K86_ICON * K86_ICON];
        static int have[K86_ICONPACKS];
        static const char *const about[K86_ICONPACKS] = { "The icons LiteKern Go came with", "Glossy glass, sky and bubbles",
                                                       "Car parts in sports-car paint", "Clean white lines",
                                                       "Neon pixel art" };
        memset(&ip, 0, sizeof(ip));
        ip.op = K86_ICONPACK_GET;
        k86_iconpack(&ip);
        for (int i = 0; i < K86_ICONPACKS; i++) {
            if (!have[i] && (ip.available >> i & 1)) {      /* each pack's Settings icon, asked for once */
                struct k86_iconpack q;
                memset(&q, 0, sizeof(q));
                q.op = K86_ICONPACK_PREVIEW;
                q.index = i;
                memcpy(q.icon, "settings", 9);
                if (!k86_iconpack(&q)) {
                    memcpy(face[i], q.px, sizeof(face[i]));
                    have[i] = 1;
                }
            }
            int there = ip.available >> i & 1;
            ui_add(&menu, (struct ui_row){ .kind = UI_CHOICE, .id = i, .label = ip.title[i],
                                           .sub = there ? about[i] : "Not in this system", .on = ip.current == i,
                                           .icon_px = have[i] ? face[i] : 0, .quiet = !there });
        }
        if (ip.current > 0 && (ip.wallpaper >> ip.current & 1)) {
            static char use[48];
            snprintf(use, sizeof(use), "Use %s's wallpaper", ip.title[ip.current]);
            ui_gap(&menu);
            ui_add(&menu, (struct ui_row){ .kind = UI_ACTION, .id = 100, .label = use,
                                           .sub = "The home screen's picture that goes with these icons" });
        }
        ui_note(&menu, "Also in home edit mode, under Style.", 0);
        return;
    }
    if (page == P_KEYLIGHT) {
        int now = k86_keylight(-1);
        for (int i = 0; i < NKEYLIGHT; i++)
            ui_add(&menu, (struct ui_row){ .kind = UI_CHOICE, .id = i, .label = keylight_choice[i], .on = now == i });
        ui_note(&menu, "The lights behind Back and Recents. Touching the keys themselves lights them.", 0);
        return;
    }
    if (page == P_AUTOLOCK) {
        for (int i = 0; i < NSAVER; i++)
            ui_add(&menu, (struct ui_row){ .kind = UI_CHOICE, .id = i, .label = saver_choice[i],
                                           .on = app.screensaver_s == saver_s[i] });
        ui_note(&menu, "Left alone this long, the phone locks itself.", 0);
        return;
    }
    for (int i = 0; i < NHOME; i++) {
        enum page p = (enum page)(i + 1);
        if (p == P_DISPLAY || p == P_BATTERY || p == P_ABOUT)
            ui_gap(&menu);              /* the groups */
        ui_add(&menu, (struct ui_row){ .kind = UI_NAV, .id = p, .label = titles[p], .value = details[i],
                                       .icon = icons[i] });
    }
}

static void menu_draw(void)
{
    menu_build();
    ui_draw(&menu, &canvas);
    ui_present_page(0);
}

/* --- Display, Wallpaper and Lock Screen --------------------------------------------------- */

/* What can be tapped on them: a row's or a target's id is its kind and index. */
enum kind { K_STYLE = 1, K_ACCENT, K_WALLPAPER, K_NONE_WALLPAPER, K_AUTOLOCK, K_LOCK_NOW, K_CLOCK_EDIT,
            K_CLOCK24, K_LOCK_DESKTOP, K_LOCK_PICTURE, K_PIN_SET, K_PIN_CHANGE, K_PIN_REMOVE, K_RESET_SCREEN,
            K_WALL_TAB, K_LOCK_WALL, K_KEYLIGHT, K_ICONS };
#define ID(kind, index) ((kind) * 100 + (index))
#define KIND(id) ((enum kind)((id) / 100))
#define INDEX(id) ((id) % 100)

static struct ui_list sheet;            /* Display's or Lock Screen's; its scroll stays while a page
                                         * opened from it is */
static struct ui_list walls;            /* Wallpaper's */
static char lock_msg[64];
static int lock_msg_bad;
static struct gfx_rect bright_r;        /* the brightness slider's card, in the page (w 0: none) */
static int bright_held, bright_value;
static uint32_t preview[PREVIEW_W * PREVIEW_H];
static int preview_ok, preview_stale = 1;

static int track_x(struct gfx_rect card)
{
    return card.x + 112;
}

static int track_w(struct gfx_rect card)
{
    return card.w - 252;
}

static void draw_brightness(struct gfx_surface *s, struct gfx_rect r, int arg, int lit)
{
    (void)arg, (void)lit;
    const struct theme *t = theme_get();
    int v = bright_held ? bright_value : machine.brightness, cx = r.x + 48, cy = r.y + r.h / 2;
    static const int ray[8][2] = { { 10, 0 }, { 7, 7 }, { 0, 10 }, { -7, 7 },
                                   { -10, 0 }, { -7, -7 }, { 0, -10 }, { 7, -7 } };
    ui_disc(s, cx, cy, 9, t->fg_dim);                      /* a sun */
    for (int i = 0; i < 8; i++)
        gfx_thick_line(s, cx + ray[i][0] * 15 / 10, cy + ray[i][1] * 15 / 10, cx + ray[i][0] * 19 / 10,
                       cy + ray[i][1] * 19 / 10, 4, t->fg_dim);
    ui_slider(s, track_x(r), cy, track_w(r), v, bright_held);
    char pct[8];
    int n = 0;
    if (v >= 100)
        pct[n++] = '1';
    if (v >= 10)
        pct[n++] = (char)('0' + v / 10 % 10);
    pct[n++] = (char)('0' + v % 10);
    pct[n++] = '%';
    pct[n] = '\0';
    text_draw(s, r.x + r.w - UI_PAD - text_width(pct, TEXT_BODY), cy - text_height(TEXT_BODY) / 2, pct,
              TEXT_BODY, t->fg_dim);
}

/* A style: a little window in it, and its name. The target is 6 px round the window
 * (the ring's place) with the name under it. */
static void draw_style(struct gfx_surface *s, struct gfx_rect r, int light, int lit)
{
    const struct theme *t = theme_get();
    static const char *const style_name[] = { "Dark", "Light" };
    struct gfx_rect w = { r.x + 6, r.y + 6, r.w - 12, 164 };
    int on = app.style == light;
    if (on || lit)
        gfx_fill_round_rect(s, w.x - 6, w.y - 6, w.w + 12, w.h + 12, 22,
                            on ? t->accent_bg : gfx_mix(t->ink, ui_card_colour(), 60));
    gfx_fill_round_rect(s, w.x, w.y, w.w, w.h, 16, light ? 0xfafafb : 0x222226);
    gfx_fill_round_rect(s, w.x + 20, w.y + 24, w.w - 40, 74, 10, light ? 0xe2e2e6 : 0x39393e);
    gfx_fill_round_rect(s, w.x + w.w - 110, w.y + 116, 90, 28, 14, t->accent_bg);
    text_draw(s, r.x + (r.w - text_width(style_name[light], TEXT_BODY)) / 2, w.y + w.h + 16, style_name[light],
              TEXT_BODY, on ? t->fg : t->fg_dim);
}

static void draw_line(struct gfx_surface *s, struct gfx_rect r, int arg, int lit)
{
    (void)arg, (void)lit;
    gfx_fill_rect(s, r.x, r.y, r.w, r.h, ui_divider_colour());
}

static void draw_accent(struct gfx_surface *s, struct gfx_rect r, int i, int lit)
{
    const struct theme *t = theme_get();
    int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    uint32_t c = app.accents[i].colour;
    if (app.accent == i || lit) {
        ui_disc(s, cx, cy, DOT_R + 9, app.accent == i ? c : gfx_mix(t->ink, ui_card_colour(), 60));
        ui_disc(s, cx, cy, DOT_R + 5, ui_card_colour());
    }
    ui_disc(s, cx, cy, DOT_R, c);
}

static int desktop_preset(void)
{
    for (int i = 0; i < app.nwallpapers; i++)
        if (!strcmp(app.wallpaper, app.wallpapers[i]))
            return i;
    return -1;
}

static int tile_selected(int id)
{
    if (!wall_for_lock)
        return KIND(id) == K_NONE_WALLPAPER ? !app.wallpaper[0]
                                            : !strcmp(app.wallpaper, app.wallpapers[INDEX(id)]);
    switch (KIND(id)) {
    case K_LOCK_DESKTOP: return !strcmp(lock.wallpaper, "desktop");
    case K_LOCK_PICTURE: return !strcmp(lock.wallpaper, "Custom");
    case K_NONE_WALLPAPER: return !strcmp(lock.wallpaper, "none");
    default: return !strcmp(lock.wallpaper, app.wallpapers[INDEX(id)]);
    }
}

/* A wallpaper to pick: the picture, ringed if it's the one, and its name under it. */
static void draw_tile(struct gfx_surface *s, struct gfx_rect r, int id, int lit)
{
    const struct theme *t = theme_get();
    struct gfx_rect pic = { r.x, r.y, THUMB_W, THUMB_H };
    int selected = tile_selected(id);
    if (selected || lit) {
        gfx_fill_round_rect(s, pic.x - 7, pic.y - 7, pic.w + 14, pic.h + 14, 29,
                            selected ? t->accent_bg : gfx_mix(t->ink, ui_bg(), 60));
        gfx_fill_round_rect(s, pic.x - 3, pic.y - 3, pic.w + 6, pic.h + 6, 25, ui_bg());
    }
    int thumb_of = KIND(id) == K_WALLPAPER ? INDEX(id) : KIND(id) == K_LOCK_DESKTOP ? desktop_preset() : -1;
    if (thumb_of >= 0 && have_thumb[thumb_of]) {
        struct gfx_surface thumb = { thumbs[thumb_of], THUMB_W, THUMB_H, THUMB_W };
        gfx_blit(s, pic.x, pic.y, &thumb, 0, 0, THUMB_W, THUMB_H);
        gfx_round_corners(s, pic.x, pic.y, pic.w, pic.h, 22, ui_bg());
    } else {
        gfx_fill_round_rect(s, pic.x, pic.y, pic.w, pic.h, 22,
                            KIND(id) == K_LOCK_PICTURE ? gfx_mix(t->accent_bg, 0x202634, 90)
                            : t->light ? 0xc8ccd6 : 0x202634);
    }
    char name[48];
    wallpaper_words(name, KIND(id) == K_NONE_WALLPAPER ? "none" : KIND(id) == K_LOCK_DESKTOP ? "desktop"
                          : KIND(id) == K_LOCK_PICTURE ? "Custom" : app.wallpapers[INDEX(id)]);
    int tw = text_width(name, TEXT_SMALL);
    text_draw_fit(s, pic.x + (tw < pic.w ? (pic.w - tw) / 2 : 0), pic.y + pic.h + 14, name, pic.w, TEXT_SMALL,
                  selected ? t->fg : t->fg_dim);
}

/* The two tabs, on a pill drawn under them. */
static void draw_pill(struct gfx_surface *s, struct gfx_rect r, int arg, int lit)
{
    (void)arg, (void)lit;
    gfx_fill_round_rect(s, r.x, r.y, r.w, r.h, r.h / 2, ui_card_colour());
}

static void draw_tab(struct gfx_surface *s, struct gfx_rect r, int i, int lit)
{
    const struct theme *t = theme_get();
    static const char *const tab_name[] = { "Home screen", "Lock screen" };
    int on = wall_for_lock == i;
    if (on || lit)
        gfx_fill_round_rect(s, r.x, r.y, r.w, r.h, r.h / 2, on ? t->accent_bg : ui_lit_colour());
    text_draw(s, r.x + (r.w - text_width(tab_name[i], TEXT_BODY)) / 2, r.y + (r.h - text_height(TEXT_BODY)) / 2,
              tab_name[i], TEXT_BODY, on ? t->accent_fg : t->fg);
}

/* The previews: read when the page is first drawn, and again in the other style (some
 * wallpapers have a light one). */
static void thumbs_load(void)
{
    if (thumbs_style == app.style)
        return;
    k86_loading(1);
    for (int i = 0; i < app.nwallpapers; i++)
        have_thumb[i] = k86_wallpaper_thumb(app.wallpapers[i], thumbs[i], THUMB_W, THUMB_H) == 0;
    k86_loading(0);
    thumbs_style = app.style;
}

static void wallpaper_build(void)
{
    struct gfx_rect bar = ui_space(&walls, TABS_H);
    ui_target(&walls, bar, UI_NONE, draw_pill, 0);
    for (int i = 0; i < 2; i++)
        ui_target(&walls, (struct gfx_rect){ bar.x + 6 + i * (bar.w - 12) / 2, bar.y + 6, (bar.w - 12) / 2,
                                             bar.h - 12 }, ID(K_WALL_TAB, i), draw_tab, i);
    int ids[K86_MAX_WALLPAPERS + 3], n = 0;
    if (wall_for_lock)
        ids[n++] = ID(K_LOCK_DESKTOP, 0);
    ids[n++] = ID(K_NONE_WALLPAPER, 0);
    for (int i = 0; i < app.nwallpapers; i++)
        ids[n++] = ID(K_WALLPAPER, i);
    if (wall_for_lock && lock.has_picture)
        ids[n++] = ID(K_LOCK_PICTURE, 0);
    int cell = THUMB_H + 14 + text_height(TEXT_SMALL), rows = (n + 2) / 3;
    int left = (canvas.w - 3 * THUMB_W - 2 * TILE_GAP) / 2;
    struct gfx_rect grid = ui_space(&walls, 4 + rows * cell + (rows - 1) * TILE_GAP);
    for (int k = 0; k < n; k++)
        ui_target(&walls, (struct gfx_rect){ left + k % 3 * (THUMB_W + TILE_GAP),
                                             grid.y + 4 + k / 3 * (cell + TILE_GAP), THUMB_W, cell },
                  ids[k], draw_tile, ids[k]);
}

static const char *saver_now(void)
{
    for (int i = 0; i < NSAVER; i++)
        if (app.screensaver_s == saver_s[i])
            return saver_label[i];
    return "";
}

static void display_build(void)
{
    if (machine.brightness >= 0) {
        ui_caption(&sheet, "Brightness");
        bright_r = ui_block(&sheet, BRIGHT_H);
        ui_target(&sheet, bright_r, UI_NONE, draw_brightness, 0);
    }
    ui_caption(&sheet, "Style");
    struct gfx_rect card = ui_block(&sheet, STYLE_H);
    int cw = (card.w - 3 * 40) / 2;
    for (int i = 0; i < 2; i++)
        ui_target(&sheet, (struct gfx_rect){ card.x + 34 + i * (cw + 40), card.y + 22, cw + 12, 232 },
                  ID(K_STYLE, i), draw_style, i);
    ui_target(&sheet, (struct gfx_rect){ card.x + UI_PAD, card.y + 270, card.w - UI_PAD, 1 }, UI_NONE,
              draw_line, 0);
    int pitch = app.naccents > 1 ? (card.w - 144) / (app.naccents - 1) : 0;
    for (int i = 0; i < app.naccents; i++)
        ui_target(&sheet, (struct gfx_rect){ card.x + 72 + i * pitch - 40, card.y + 286, 80, 80 },
                  ID(K_ACCENT, i), draw_accent, i);
    ui_add(&sheet, (struct ui_row){ .kind = UI_NAV, .id = ID(K_AUTOLOCK, 0), .label = "Auto-Lock",
                                    .value = saver_now() });
    int keys = k86_keylight(-1);
    ui_add(&sheet, (struct ui_row){ .kind = UI_NAV, .id = ID(K_KEYLIGHT, 0), .label = "Key Lights",
                                    .value = keys >= 0 && keys < NKEYLIGHT ? keylight_label[keys] : "" });
    static struct k86_iconpack ipk;
    memset(&ipk, 0, sizeof(ipk));
    ipk.op = K86_ICONPACK_GET;
    k86_iconpack(&ipk);
    ui_add(&sheet, (struct ui_row){ .kind = UI_NAV, .id = ID(K_ICONS, 0), .label = "App Icons",
                                    .value = ipk.current >= 0 && ipk.current < K86_ICONPACKS ? ipk.title[ipk.current] : "" });
    if (machine.brightness >= 0) {      /* the panel's colours, if they go wrong */
        ui_gap(&sheet);
        ui_add(&sheet, (struct ui_row){ .kind = UI_ACTION, .id = ID(K_RESET_SCREEN, 0), .label = "Reset Screen",
                                        .sub = "If the colours look wrong" });
    }
}

static void draw_preview(struct gfx_surface *s, struct gfx_rect r, int arg, int lit)
{
    (void)arg;
    if (lit)
        gfx_fill_round_rect(s, r.x - 6, r.y - 6, r.w + 12, r.h + 12, 30,
                            gfx_mix(theme_get()->ink, ui_bg(), 60));
    if (preview_ok) {
        struct gfx_surface p = { preview, PREVIEW_W, PREVIEW_H, PREVIEW_W };
        gfx_blit(s, r.x, r.y, &p, 0, 0, PREVIEW_W, PREVIEW_H);
        gfx_round_corners(s, r.x, r.y, r.w, r.h, 24, lit ? gfx_mix(theme_get()->ink, ui_bg(), 60) : ui_bg());
    } else {
        gfx_fill_round_rect(s, r.x, r.y, r.w, r.h, 24, 0x202634);
    }
}

static void lock_build(void)
{
    struct gfx_rect room = ui_space(&sheet, PREVIEW_H);     /* a tap on the picture: Clock Style */
    ui_target(&sheet, (struct gfx_rect){ room.x + (room.w - PREVIEW_W) / 2, room.y, PREVIEW_W, PREVIEW_H },
              ID(K_CLOCK_EDIT, 0), draw_preview, 0);
    ui_add(&sheet, (struct ui_row){ .kind = UI_NAV, .id = ID(K_CLOCK_EDIT, 0), .label = "Clock Style",
                                    .value = clockedit_font_name(lock.clock_font) });
    ui_add(&sheet, (struct ui_row){ .kind = UI_SWITCH, .id = ID(K_CLOCK24, 0), .label = "24-Hour Clock",
                                    .on = lock.clock24 });
    static char wall[48];
    wallpaper_words(wall, lock.wallpaper);
    ui_add(&sheet, (struct ui_row){ .kind = UI_NAV, .id = ID(K_LOCK_WALL, 0), .label = "Wallpaper",
                                    .value = wall });
    ui_gap(&sheet);
    if (has_pin()) {
        ui_add(&sheet, (struct ui_row){ .kind = UI_NAV, .id = ID(K_PIN_CHANGE, 0), .label = "Change PIN" });
        ui_add(&sheet, (struct ui_row){ .kind = UI_DANGER, .id = ID(K_PIN_REMOVE, 0), .label = "Remove PIN" });
    } else {
        ui_add(&sheet, (struct ui_row){ .kind = UI_ACTION, .id = ID(K_PIN_SET, 0), .label = "Set PIN" });
    }
    ui_note(&sheet, lock_msg[0] ? lock_msg : has_pin() ? "A PIN unlocks the phone."
                                                       : "No PIN: a swipe up unlocks the phone.",
            lock_msg[0] && lock_msg_bad);
    ui_add(&sheet, (struct ui_row){ .kind = UI_ACTION, .id = ID(K_LOCK_NOW, 0), .label = "Lock Now" });
}

static struct ui_list *page_sheet(void)
{
    return page == P_WALLPAPER ? &walls : &sheet;
}

static void sheet_draw(void)
{
    if (!bright_held)
        k86_machine(&machine);            /* the brightness may have been changed in the control centre */
    if (page == P_LOCK && preview_stale) {  /* made only when it may have changed: it takes a moment */
        k86_loading(1);
        preview_ok = k86_lock_preview(&lock, preview, PREVIEW_W, PREVIEW_H) == 0;
        k86_loading(0);
        preview_stale = 0;
    }
    if (page == P_WALLPAPER)
        thumbs_load();
    ui_clear(page_sheet(), canvas.w);
    bright_r.w = 0;
    if (page == P_DISPLAY)
        display_build();
    else if (page == P_WALLPAPER)
        wallpaper_build();
    else
        lock_build();
    ui_draw(page_sheet(), &canvas);
    pin_draw();
    ui_present_page(pin_dim());
}

/* --- About Phone --------------------------------------------------------------------------- */

/* --- pages --------------------------------------------------------------------------------- */

static void draw(void)
{
    switch (page) {
    case P_HOME:
    case P_AUTOLOCK:
    case P_KEYLIGHT:
    case P_ICONS:   menu_draw(); break;
    case P_WIFI:    network_page_draw(); break;
    case P_BATTERY:
    case P_TIME:    system_page_draw(); break;
    case P_ABOUT:   about_draw(); break;
    default:        sheet_draw(); break;
    }
}

static void reload(void)
{
    k86_appearance(&app);
    k86_lock_settings(&lock, 0);
    k86_machine(&machine);
    k86_users(&users);
}

static void header(void)
{
    struct k86_header h;
    memset(&h, 0, sizeof(h));
    copy(h.title, titles[page], sizeof(h.title));
    k86_header(&h);                         /* the window's name; the bar that shows is ours */
    ui_bar_set(titles[page], page != P_HOME);
}

/* The timer: a frame at a time while a list glides after a flick, else
 * every 2 s on the pages that refresh themselves, else off. */
static uint32_t next_refresh;

static int sheet_page(void)
{
    return page == P_DISPLAY || page == P_WALLPAPER || page == P_LOCK;
}

/* The list on show, which a flick may leave gliding. */
static struct ui_list *page_ui(void)
{
    return kit_page() ? &menu : sheet_page() ? page_sheet() : page == P_WIFI ? network_page_ui()
           : page == P_ABOUT ? about_ui() : system_page_ui();
}

static void draw(void);

static void timer_follow(void)
{
    static uint32_t was = 1;
    uint32_t want = ui_gliding(page_ui()) ? 16 : page == P_WIFI && network_page_spinning() ? 33
                    : page == P_WIFI || page == P_BATTERY || page == P_TIME ? 2000 : 0;
    if (want != was)
        k86_timer_set(want);
    was = want;
}

static void timer(void)
{
    uint32_t now = k86_uptime_ms();
    if (ui_gliding(page_ui())) {
        ui_tick(page_ui(), now);
        draw();
    }
    if (page == P_WIFI)
        network_page_frame(now);
    if ((page == P_WIFI || page == P_BATTERY || page == P_TIME) && (int32_t)(now - next_refresh) >= 0) {
        next_refresh = now + 2000;
        if (page == P_WIFI)
            network_page_tick();
        else
            system_page_tick();
    }
}

static void show_page(enum page p);

/* The Wallpaper page, on a tab; Back goes where it was opened from. */
static void open_wallpaper(int for_lock)
{
    wall_for_lock = for_lock;
    parents[P_WALLPAPER] = for_lock ? P_LOCK : P_HOME;
    show_page(P_WALLPAPER);
}

static void show_page(enum page p)
{
    if (p == page)
        return;
    pin_cancel();
    int returning = parents[page] == p;     /* back up to it: it stays as it was left */
    ui_page_turn(!returning);               /* it slides: in deeper, out back up (sdk/ui.h) */
    page = p;
    k86_logf("settings: page %s", names[page]);
    if (page == P_ABOUT)
        about_open(&canvas, app.wallpaper);
    header();
    next_refresh = k86_uptime_ms() + 2000;  /* Wi-Fi, Battery, Date and Time refresh themselves */
    if (!returning && (p == P_DISPLAY || p == P_LOCK))
        ui_reset(&sheet);
    if (p == P_WALLPAPER)
        ui_reset(&walls);
    sheet.pressed = UI_NONE;
    preview_stale = 1;
    lock_msg[0] = '\0';
    reload();
    switch (page) {
    case P_HOME:
    case P_AUTOLOCK:
    case P_KEYLIGHT:
    case P_ICONS:
        home_details();
        ui_reset(&menu);
        menu_draw();
        break;
    case P_WIFI:
        network_page_open(&canvas);
        break;
    case P_BATTERY:
        system_page_open(&canvas, SYSTEM_BATTERY);
        break;
    case P_TIME:
        system_page_open(&canvas, SYSTEM_TIME);
        break;
    default:
        draw();
    }
}

static void pin_done(const char *message, int bad)
{
    copy(lock_msg, message, sizeof(lock_msg));
    lock_msg_bad = bad;
    k86_users(&users);
    sheet_draw();
}

static void set_lock_wallpaper(const char *w, const char *what)
{
    memset(lock.wallpaper, 0, sizeof(lock.wallpaper));
    memcpy(lock.wallpaper, w, strlen(w) < sizeof(lock.wallpaper) ? strlen(w) : sizeof(lock.wallpaper) - 1);
    k86_logf("settings: lock screen background %s", what);
    k86_lock_settings(&lock, 1);
    k86_lock_settings(&lock, 0);
    preview_stale = 1;
}

static void choose(int id)
{
    enum kind kind = KIND(id);
    int i = INDEX(id);
    if (page == P_WALLPAPER && wall_for_lock && (kind == K_WALLPAPER || kind == K_NONE_WALLPAPER)) {
        if (kind == K_WALLPAPER)
            set_lock_wallpaper(app.wallpapers[i], app.wallpapers[i]);
        else
            set_lock_wallpaper("none", "none");
        return;
    }
    switch (kind) {
    case K_LOCK_DESKTOP:
        set_lock_wallpaper("desktop", "the desktop's");
        return;
    case K_LOCK_PICTURE:
        set_lock_wallpaper("Custom", "its picture");
        return;
    case K_LOCK_NOW:
        k86_log("settings: lock now");
        k86_lock();
        return;
    case K_RESET_SCREEN: {
        int err = k86_brightness_set(100);      /* full brightness, sent to the panel afresh */
        k86_logf("settings: reset screen: %s", err ? "refused" : "done");
        return;
    }
    case K_PIN_SET:
    case K_PIN_CHANGE:
    case K_PIN_REMOVE:
        lock_msg[0] = '\0';
        pin_start(&canvas, kind == K_PIN_SET ? PIN_SET : kind == K_PIN_CHANGE ? PIN_CHANGE : PIN_REMOVE,
                  has_pin(), users.current, pin_done, sheet_draw);
        return;
    case K_CLOCK_EDIT:
        clockedit_open(&canvas, &lock);
        return;
    case K_CLOCK24:
        lock.clock24 = !lock.clock24;
        k86_logf("settings: lock screen 24-hour clock %s", lock.clock24 ? "on" : "off");
        k86_lock_settings(&lock, 1);
        preview_stale = 1;
        return;
    case K_STYLE:
        k86_logf("settings: style %s", i ? "light" : "dark");
        k86_appearance_set(i, -1, 0);
        break;
    case K_ACCENT:
        k86_logf("settings: accent %s", app.accents[i].name);
        k86_appearance_set(-1, i, 0);
        break;
    case K_WALLPAPER:
        k86_logf("settings: background %s", app.wallpapers[i]);
        k86_appearance_set(-1, -1, app.wallpapers[i]);
        break;
    case K_NONE_WALLPAPER:
        k86_log("settings: background none");
        k86_appearance_set(-1, -1, "");
        break;
    case K_AUTOLOCK:
        show_page(P_AUTOLOCK);
        return;
    case K_KEYLIGHT:
        show_page(P_KEYLIGHT);
        return;
    case K_ICONS:
        show_page(P_ICONS);
        return;
    case K_LOCK_WALL:
        open_wallpaper(1);
        return;
    case K_WALL_TAB:
        if (wall_for_lock != i) {
            wall_for_lock = i;
            ui_reset(&walls);
        }
        return;
    }
    k86_appearance(&app);                   /* a new theme's redraw comes with K86_EVENT_THEME */
}

/* On Display and Lock Screen: the brightness slider takes a finger that starts on it;
 * the rest is the list's. */
static void sheet_pointer(const struct k86_event *ev)
{
    struct wg_pointer p = wg_pointer_make(ev->x, ev->y, ev->buttons, ev->changed, ev->time_ms);
    int y = p.y + sheet.scroll;
    struct ui_list *list = page_sheet();
    if (bright_r.w && (bright_held || (p.down && p.x >= track_x(bright_r) - UI_KNOB_R - 8 &&
                                       p.x <= track_x(bright_r) + track_w(bright_r) + UI_KNOB_R + 8 &&
                                       y >= bright_r.y && y < bright_r.y + bright_r.h))) {
        int v = (p.x - track_x(bright_r)) * 100 / (track_w(bright_r) > 0 ? track_w(bright_r) : 1);
        bright_value = v < 5 ? 5 : v > 100 ? 100 : v;
        bright_held = p.held;
        sheet.glide = 0;
        if (!p.held) {                      /* let go: set */
            int err = k86_brightness_set(bright_value);
            k86_logf("settings: brightness %d: %s", bright_value, err ? "refused" : "set");
            k86_machine(&machine);
        }
        sheet_draw();
        return;
    }
    int id = ui_pointer(list, ev);
    if (id != UI_NONE) {
        enum page was = page;
        choose(id);
        if (page != was || clockedit_active() || pin_active())
            return;                         /* what opened has drawn itself */
        list->dirty = 1;
    }
    if (list->dirty)
        sheet_draw();
}

/* A row of the main list or Auto-Lock was chosen, or none (then redraw if it changed). */
static void menu_chose(int id)
{
    if (id != UI_NONE && page == P_HOME) {
        if (id == P_WALLPAPER)
            open_wallpaper(0);
        else
            show_page((enum page)id);
        return;
    }
    if (id != UI_NONE && page == P_ICONS) {
        struct k86_iconpack q;
        memset(&q, 0, sizeof(q));
        q.op = id == 100 ? K86_ICONPACK_WALLPAPER : K86_ICONPACK_SET;
        q.index = id;
        if (id == 100) {
            q.op = K86_ICONPACK_GET;
            k86_iconpack(&q);
            q.index = q.current;
            q.op = K86_ICONPACK_WALLPAPER;
        }
        int err = k86_iconpack(&q);
        k86_logf("settings: icons %s%s%s", id == 100 ? "wallpaper of " : "", q.title[q.index], err ? " failed" : "");
        menu.dirty = 1;
    } else if (id != UI_NONE && page == P_KEYLIGHT) {
        k86_logf("settings: key lights %s", keylight_label[id]);
        k86_keylight(id);
        menu.dirty = 1;
    } else if (id != UI_NONE) {
        k86_logf("settings: auto-lock %s", saver_label[id]);
        k86_screensaver_set(saver_s[id]);
        k86_appearance(&app);               /* no theme change: redraw here */
        menu.dirty = 1;
    }
    if (menu.dirty)
        menu_draw();
}

/* Back (Esc): a dialog first, then up a level. */
static int busy(void)
{
    return pin_active() || (page == P_WIFI && network_page_busy()) || (page == P_ABOUT && about_editing());
}

/* A text box is open: the keyboard comes up. */
static int typing(void)
{
    return (page == P_WIFI && network_page_typing()) || (page == P_ABOUT && about_editing());
}

static void key(const struct key_event *k)
{
    if (pin_active()) {
        pin_key(k);
        return;
    }
    if (page == P_WIFI && network_page_busy()) {
        network_page_key(k);
        return;
    }
    if (page == P_ABOUT && about_key(k))
        return;
    if (k->pressed && k->key == KEY_ESC && page != P_HOME) {
        show_page(parents[page]);
        return;
    }
    switch (page) {
    case P_HOME:
    case P_AUTOLOCK:
    case P_KEYLIGHT:
    case P_ICONS:
        menu_chose(ui_key(&menu, k));
        break;
    case P_WIFI:    network_page_key(k); break;
    case P_BATTERY:
    case P_TIME:    system_page_key(k); break;
    case P_DISPLAY:
        /* Left/Right walk the accents; L and D pick the style. */
        if (!k->pressed)
            break;
        if (k->key == KEY_LEFT && app.accent > 0)
            choose(ID(K_ACCENT, app.accent - 1));
        else if (k->key == KEY_RIGHT && app.accent + 1 < app.naccents)
            choose(ID(K_ACCENT, app.accent + 1));
        else if (k->ascii == 'l' || k->ascii == 'd')
            choose(ID(K_STYLE, k->ascii == 'l'));
        break;
    default:
        break;
    }
}

static void relayout(void)
{
    pin_layout();
    switch (page) {
    case P_WIFI:    network_page_layout(); break;
    case P_HOME:
    default:        break;                      /* the kit's pages: built as they're drawn */
    }
}

/* The window's size: the bar's, and the body's under it. */
static void resize(int w, int h)
{
    whole.w = w;
    whole.h = h;
    ui_bind(&whole);
    canvas = ui_body();
}

/* A pointer event for the top bar (1: dealt with, and *tapped says on what), or else
 * moved into the body's coordinates, for the page. */
static int bar_takes(struct k86_event *ev, enum ui_tapped *tapped)
{
    if (ui_bar_pointer(ev, tapped))
        return 1;
    ev->y -= UI_BAR_H;
    return 0;
}

int main(void)
{
    if (k86_window_open(&win))
        return 1;
    whole = (struct gfx_surface){ win.canvas, win.w, win.h, win.stride };
    resize(win.w, win.h);
    k86_window_bare(1);                         /* no header bar of the shell's: ui.c draws ours */
    network_page_available();               /* logs what there is */
    reload();
    ui_reset(&menu);
    ui_reset(&sheet);
    header();
    home_details();
    menu_draw();
    k86_log("settings: open");

    for (;;) {
        struct k86_event ev;
        if (clockedit_active()) {
            k86_back_wanted(1);
            k86_keyboard_wanted(0);
            if (k86_wait_event(&ev))
                return 1;
            if (ev.type == K86_EVENT_CLOSE)
                return 0;
            if (ev.type == K86_EVENT_RESIZE)
                resize(ev.x, ev.y);
            if (ev.type == K86_EVENT_POINTER) {
                enum ui_tapped tapped;
                if (bar_takes(&ev, &tapped)) {
                    if (tapped == UI_TAPPED_ACTION)
                        clockedit_reset();
                    if (tapped != UI_TAPPED_BACK)
                        continue;
                    ev = (struct k86_event){ .type = K86_EVENT_KEY, .key = { .pressed = 1, .key = KEY_ESC } };
                }
            }
            if (clockedit_event(&ev)) {             /* it's done */
                k86_lock_settings(&lock, 0);
                preview_stale = 1;
                header();
                draw();
            }
            continue;
        }
        k86_back_wanted(page != P_HOME || busy());     /* the phone's Back: back to the list */
        k86_keyboard_wanted(pin_active() ? K86_KEYBOARD_NUMBERS : typing());
        timer_follow();
        if (k86_wait_event(&ev))
            return 1;
        switch (ev.type) {
        case K86_EVENT_POINTER: {
            enum ui_tapped tapped;
            if (bar_takes(&ev, &tapped)) {
                if (tapped == UI_TAPPED_BACK)       /* as the phone's Back: a dialog first */
                    key(&(struct key_event){ .pressed = 1, .key = KEY_ESC });
                break;
            }
            if (pin_active())
                pin_pointer(&ev);
            else if (kit_page())
                menu_chose(ui_pointer(&menu, &ev));
            else if (page == P_WIFI)
                network_page_pointer(&ev);
            else if (page == P_BATTERY || page == P_TIME)
                system_page_pointer(&ev);
            else if (sheet_page())
                sheet_pointer(&ev);
            else if (page == P_ABOUT)
                about_pointer(&ev);
            break;
        }
        case K86_EVENT_SCROLL:
            ev.y -= UI_BAR_H;
            if (kit_page()) {
                ui_wheel(&menu, ev.id);
                if (menu.dirty)
                    menu_draw();
            } else if (sheet_page()) {
                ui_wheel(page_sheet(), ev.id);
                if (page_sheet()->dirty)
                    sheet_draw();
            } else if (page == P_WIFI)
                network_page_scroll(&ev);
            else if (page == P_BATTERY || page == P_TIME)
                system_page_scroll(&ev);
            else if (page == P_ABOUT)
                about_scroll(&ev);
            break;
        case K86_EVENT_KEY:
            key(&ev.key);
            break;
        case K86_EVENT_TIMER:
            timer();
            break;
        case K86_EVENT_THEME:
            reload();
            home_details();
            preview_stale = 1;
            relayout();
            draw();
            break;
        case K86_EVENT_RESIZE:
            resize(ev.x, ev.y);
            relayout();
            draw();
            break;
        case K86_EVENT_CLOSE:   return 0;
        default:                break;
        }
    }
}

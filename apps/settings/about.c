/* LiteKern Go: About Phone, in the kit's cards and rows (ui.h). "LiteKern Go" over the version in
 * very large figures, tiles for the phone's name (tap to rename it), processor, memory, screen and
 * storage, then the software, how it's doing, Run Setup Again, and who made what. Settings is a Linux program, so it reads /proc and
 * /sys itself. Tap the version seven times. Logged for the tests. */
/* Long values are cut to fit on purpose. */
#pragma GCC diagnostic ignored "-Wformat-truncation"
#include "apps/settings/about.h"
#include "apps/settings/bigdigits.h"
#include "sdk/ui.h"
#include <string.h>
#include "kernel/text.h"
#include "kernel/theme.h"
#include "kernel/widget.h"

#include <stdio.h>
#include <stdlib.h>
#include <sys/utsname.h>
#include <unistd.h>

#define LKX_GO_VERSION "12"          /* its figures: tools/make-about-digits.py */
#ifndef LKX_BUILD
#define LKX_BUILD "0"
#endif
#define HERO_H 400                      /* the name and the version */
#define SOFT_W 45                       /* the wallpaper behind them, blurred: made small (kernel/gfx.h) */
#define SOFT_H 80
#define THUMB_W 180
#define THUMB_H 320
#define TILE_H 128
#define TILE_GAP 16
#define NAME_FILE "phone-name.txt"
#define EGG_TAPS 7
#define ID_RENAME 1
#define ID_VERSION 2
#define ID_SETUP 3

static struct gfx_surface *cv;
static struct ui_list list;
static char name[48] = "Galaxy A5";
static struct wg_entry entry;
static int editing, egg_taps, egg;
static int fresh;                       /* renaming, nothing typed yet: the first key replaces it */
struct row {
    const char *label;
    char value[64];
};
static struct row hardware[6], software[4], status[3];
static char storage_line[64];
static int mem_used_pct;
static uint32_t soft[SOFT_W * SOFT_H];
static int have_soft;

static const struct theme *T(void) { return theme_get(); }

static int read_text(const char *path, char *out, int room)
{
    FILE *f = fopen(path, "r");
    int n = f ? (int)fread(out, 1, (size_t)room - 1, f) : 0;
    if (f)
        fclose(f);
    out[n > 0 ? n : 0] = 0;
    return n > 0 ? 0 : -1;
}

static long meminfo(const char *key)
{
    char text[2048], *p;
    if (read_text("/proc/meminfo", text, sizeof(text)) || !(p = strstr(text, key)))
        return 0;
    return strtol(p + strlen(key), 0, 10);
}

static void gather(void)
{
    char text[256];
    struct utsname u;
    struct k86_machine m;
    struct k86_net net;
    struct k86_volume vols[4];
    long cores = sysconf(_SC_NPROCESSORS_CONF), mhz = 0, total = meminfo("MemTotal:"), avail = meminfo("MemAvailable:");
    if (!read_text("/sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_max_freq", text, sizeof(text)))
        mhz = strtol(text, 0, 10) / 1000;
#ifdef __aarch64__
    hardware[0] = (struct row){ "Model", "Galaxy A5 (2015), SM-A500FU" };
    hardware[2] = (struct row){ "Graphics", "Adreno 306 (drawn by the CPU)" };
    hardware[3] = (struct row){ "Display", "5.0 inch, 720 x 1280" };
    snprintf(hardware[1].value, sizeof(hardware[1].value), "Snapdragon 410, %ld cores, %ld MHz", cores, mhz);
#else
    hardware[0] = (struct row){ "Model", "A virtual machine" };
    hardware[2] = (struct row){ "Graphics", "Drawn by the CPU" };
    snprintf(hardware[3].value, sizeof(hardware[3].value), "%d x %d", cv->w, cv->h);
    hardware[3].label = "Display";
    snprintf(hardware[1].value, sizeof(hardware[1].value), mhz ? "%ld cores, %ld MHz" : "%ld cores", cores, mhz);
#endif
    hardware[1].label = "Processor";
    hardware[4].label = "Memory";
    mem_used_pct = total ? (int)((total - avail) * 100 / total) : 0;
    snprintf(hardware[4].value, sizeof(hardware[4].value), "%ld MB used of %ld MB", (total - avail) / 1024, total / 1024);
    hardware[5].label = "Storage";
    snprintf(hardware[5].value, sizeof(hardware[5].value), "Unknown");
    snprintf(storage_line, sizeof(storage_line), "Unknown");
    int nv = k86_volumes(vols, 4);
    for (int i = 0; i < nv && i < 4; i++)
        if (vols[i].supported) {
            snprintf(storage_line, sizeof(storage_line), "%u MB free", vols[i].free_kib / 1024);
            break;
        }
    snprintf(hardware[5].value, sizeof(hardware[5].value), "%s", storage_line);

    software[0].label = "LiteKern Go";
    snprintf(software[0].value, sizeof(software[0].value), "%s (Build %s)", LKX_GO_VERSION, LKX_BUILD);
    software[1].label = "Linux";
    snprintf(software[1].value, sizeof(software[1].value), "%s", uname(&u) ? "Unknown" : u.release);
    software[2] = (struct row){ "Started by", "lk2nd, then our own init" };
    software[3].label = "Up for";
    long up = read_text("/proc/uptime", text, sizeof(text)) ? 0 : strtol(text, 0, 10);
    if (up >= 3600)
        snprintf(software[3].value, sizeof(software[3].value), "%ld h %ld min", up / 3600, up / 60 % 60);
    else
        snprintf(software[3].value, sizeof(software[3].value), "%ld min", up / 60);

    status[0].label = "Wi-Fi";
    status[1].label = "IP address";
    status[2].label = "Battery";
    memset(&net, 0, sizeof(net));
    k86_net_status(&net);
    snprintf(status[0].value, sizeof(status[0].value), "%s", net.wifi == K86_NET_UP ? net.ssid : "Not connected");
    snprintf(status[1].value, sizeof(status[1].value), "%s", net.address[0] ? net.address : "None");
    if (k86_machine(&m) == 0 && m.battery >= 0)
        snprintf(status[2].value, sizeof(status[2].value), "%d%%%s", m.battery,
                 m.charging == K86_BATTERY_CHARGING ? ", charging" : m.charging == K86_BATTERY_FULL ? ", full" : "");
    else
        snprintf(status[2].value, sizeof(status[2].value), "No battery");
}

static void name_load(void)
{
    char home[K86_PATH_MAX], got[sizeof(name)];
    int vol = k86_home(home), n;
    /* Into its own buffer: a failed read still hands back a cleared one. */
    n = vol >= 0 ? k86_read(vol, home, NAME_FILE, got, sizeof(got) - 1) : -1;
    if (n > 0) {
        got[n] = 0;
        memcpy(name, got, (size_t)n + 1);
    }
}

static void name_save(void)
{
    char home[K86_PATH_MAX];
    int vol = k86_home(home);
    if (vol >= 0)
        k86_write(vol, home, NAME_FILE, name, (uint32_t)strlen(name));
    k86_logf("settings: phone named %s", name);
}

const char *about_phone_name(void)
{
    static int loaded;
    if (!loaded) {
        loaded = 1;
        name_load();
    }
    return name;
}

void about_open(struct gfx_surface *canvas, const char *wallpaper)
{
    cv = canvas;
    ui_reset(&list);
    editing = 0;
    egg_taps = 0;
    egg = 0;
    about_phone_name();
    gather();
    static uint32_t thumb[THUMB_W * THUMB_H];
    have_soft = wallpaper && wallpaper[0] && k86_wallpaper_thumb(wallpaper, thumb, THUMB_W, THUMB_H) == 0;
    if (have_soft) {
        struct gfx_surface t = { thumb, THUMB_W, THUMB_H, THUMB_W };
        gfx_shrink(&t, soft, SOFT_W, SOFT_H);
        gfx_box_blur(soft, SOFT_W, SOFT_H, 3, 3);
    }
    k86_log("settings: about");
}

/* --- the page ------------------------------------------------------------------------------ */

/* A figure's coverage, blended in the colour. */
static void draw_digit(struct gfx_surface *s, int x, int y, const struct bigdigit *d, uint32_t colour)
{
    for (int j = 0; j < d->h; j++) {
        if (y + j < 0 || y + j >= s->h)
            continue;                   /* scrolled off */
        uint32_t *row = s->px + (size_t)(y + j) * (size_t)s->stride;
        for (int i = 0; i < d->w; i++) {
            int a = d->cov[j * d->w + i];
            if (a && x + i >= 0 && x + i < s->w)
                row[x + i] = gfx_mix(colour, row[x + i], (uint32_t)a);
        }
    }
}

/* "LiteKern Go", the version very large in the accent, the build. */
static void draw_hero(struct gfx_surface *s, struct gfx_rect r, int arg, int lit)
{
    (void)arg, (void)lit;
    const struct theme *t = T();
    const char *title = "LiteKern Go";
    if (have_soft) {                    /* the wallpaper, blurred, edge to edge, fading into the page */
        int top = r.y - UI_SIDE > 0 ? r.y - UI_SIDE : 0, foot = r.y + r.h < s->h ? r.y + r.h : s->h;
        int from = r.y - UI_SIDE, tall = r.h + UI_SIDE, bh = s->w * SOFT_H / SOFT_W;
        if (foot > top) {
            struct gfx_surface band = { s->px + (size_t)top * (size_t)s->stride, s->w, foot - top, s->stride };
            gfx_scale_mix(&band, 0, from + (tall - bh) / 2 - top, s->w, bh, soft, SOFT_W, SOFT_H, 256, 40);
        }
        for (int yy = top; yy < foot; yy++) {
            int y = yy - from, edge = y < 48 ? 255 - y * 255 / 48 : y > tall - 140 ? (y - (tall - 140)) * 255 / 140 : 0;
            if (edge <= 0)
                continue;
            uint32_t *p = s->px + (size_t)yy * (size_t)s->stride;
            for (int x = 0; x < s->w; x++)
                p[x] = gfx_mix(ui_bg(), p[x], (uint32_t)(edge > 255 ? 255 : edge));
        }
    }
    text_draw(s, r.x + (r.w - text_width(title, TEXT_HEADING)) / 2, r.y + 36, title, TEXT_HEADING, t->fg);
    int wide = 0;
    for (int i = 0; i < BIGDIGITS; i++)
        wide += bigdigits[i].adv;
    int x = r.x + (r.w - wide) / 2, y = r.y + 108;
    for (int i = 0; i < BIGDIGITS; i++) {
        draw_digit(s, x + (bigdigits[i].adv - bigdigits[i].w) / 2, y + bigdigits[i].dy, &bigdigits[i], t->accent);
        x += bigdigits[i].adv;
    }
    char build[48];
    snprintf(build, sizeof(build), "Build %s", LKX_BUILD);
    text_draw(s, r.x + (r.w - text_width(build, TEXT_SMALL)) / 2, r.y + HERO_H - 52, build, TEXT_SMALL, t->fg_dim);
}

static const char *tile_label[3] = { "Processor", "Memory", "Screen" };

/* A tile: a small grey word over its value. arg 0 the name, 1 to 3 the hardware. */
static void draw_tile(struct gfx_surface *s, struct gfx_rect r, int arg, int lit)
{
    const struct theme *t = T();
    char value[64];
    const char *label = arg == 4 ? "Storage" : arg ? tile_label[arg - 1] : "Phone name";
    gfx_fill_round_rect(s, r.x, r.y, r.w, r.h, UI_RADIUS, lit ? ui_lit_colour() : ui_card_colour());
    if (!arg)
        snprintf(value, sizeof(value), "%s", name);
    else if (arg == 4)
        snprintf(value, sizeof(value), "%s", storage_line);
#ifdef __aarch64__
    else if (arg == 1)
        snprintf(value, sizeof(value), "Snapdragon 410");
    else if (arg == 2)
        snprintf(value, sizeof(value), "2 GB");
    else
        snprintf(value, sizeof(value), "5\" 720x1280");
#else
    else if (arg == 1)
        snprintf(value, sizeof(value), "%s", hardware[1].value);
    else if (arg == 2)
        snprintf(value, sizeof(value), "%ld MB", meminfo("MemTotal:") / 1024);
    else
        snprintf(value, sizeof(value), "%d x %d", cv->w, cv->h);
#endif
    text_draw(s, r.x + UI_PAD, r.y + 20, label, TEXT_SMALL, t->fg_dim);
    text_draw_fit(s, r.x + UI_PAD, r.y + 64, value, r.w - 2 * UI_PAD, TEXT_HEADING, t->fg);
    if (!arg)                           /* it can be tapped */
        text_draw(s, r.x + r.w - UI_PAD - text_width("Rename", TEXT_SMALL), r.y + 20, "Rename", TEXT_SMALL,
                  t->accent);
}

/* The box the new name is typed in. */
static void draw_entry(struct gfx_surface *s, struct gfx_rect r, int arg, int lit)
{
    (void)arg, (void)lit;
    entry.r = (struct gfx_rect){ r.x + UI_PAD, r.y + UI_PAD, r.w - 2 * UI_PAD, T()->row_h };
    entry.under = ui_card_colour();
    wg_entry_draw(s, &entry);
}

static const char *const credits[] = {
    "Made for my brother, from scratch, by hand.",
    "Built on Linux, lk2nd (msm8916-mainline),",
    "Buildroot, libcurl and OpenSSL. Type in",
    "Figtree, Ubuntu and DejaVu fonts. Camera",
    "registers from NVIDIA's Tegra driver.",
};
#define NCREDITS ((int)(sizeof(credits) / sizeof(credits[0])))

static int credit_pitch(void)
{
    return text_height(TEXT_SMALL) + 8;
}

static void draw_credits(struct gfx_surface *s, struct gfx_rect r, int arg, int lit)
{
    (void)arg, (void)lit;
    for (int i = 0; i < NCREDITS; i++)
        text_draw_fit(s, r.x + UI_PAD, r.y + UI_PAD + i * credit_pitch(), credits[i], r.w - 2 * UI_PAD,
                      TEXT_SMALL, T()->fg_dim);
}

static void info(const char *title, const struct row *rows, int n)
{
    ui_caption(&list, title);
    for (int i = 0; i < n; i++)
        ui_add(&list, (struct ui_row){ .kind = UI_VALUE, .id = UI_NONE,
                                       .label = rows[i].label, .value = rows[i].value, .quiet = 1 });
}

static void build(void)
{
    ui_clear(&list, cv->w);
    if (editing) {
        struct gfx_rect box = ui_block(&list, 2 * UI_PAD + T()->row_h);
        ui_target(&list, box, UI_NONE, draw_entry, 0);
        ui_note(&list, "Enter to save, Back to cancel", 0);
    } else {
        struct gfx_rect hero = ui_space(&list, HERO_H);
        ui_target(&list, hero, ID_VERSION, draw_hero, 0);
        struct gfx_rect grid = ui_space(&list, 2 * TILE_H + TILE_GAP);
        int w = (grid.w - TILE_GAP) / 2;
        for (int i = 0; i < 4; i++)
            ui_target(&list, (struct gfx_rect){ grid.x + i % 2 * (w + TILE_GAP), grid.y + i / 2 * (TILE_H + TILE_GAP),
                                                w, TILE_H },
                      i ? UI_NONE : ID_RENAME, draw_tile, i);
        struct gfx_rect store = ui_space(&list, TILE_H);
        ui_target(&list, store, UI_NONE, draw_tile, 4);
    }
    ui_caption(&list, "This phone");
    const struct row *own[3] = { &hardware[0], &hardware[2], &hardware[4] };
    for (int i = 0; i < 3; i++)
        ui_add(&list, (struct ui_row){ .kind = UI_VALUE, .id = UI_NONE, .label = own[i]->label,
                                       .value = own[i]->value, .quiet = 1,
                                       .meter = i == 2 ? (mem_used_pct > 1 ? mem_used_pct : 1) : 0 });
    info("Software", software, 4);
    info("Right now", status, 3);
    ui_gap(&list);                      /* the first-run setup, to see it again */
    ui_add(&list, (struct ui_row){ .kind = UI_ACTION, .id = ID_SETUP, .label = "Run Setup Again",
                                   .sub = "Nothing is reset" });
    ui_caption(&list, "Credits");
    struct gfx_rect box = ui_block(&list, 2 * UI_PAD + NCREDITS * credit_pitch() - 8);
    ui_target(&list, box, UI_NONE, draw_credits, 0);
}

void about_draw(void)
{
    const struct theme *t = T();
    build();
    ui_draw(&list, cv);
    if (egg) {                                  /* found it */
        const char *a = "You found the egg!", *b = "Hi from Zach and Claude";
        int cx = cv->w / 2, bw = 560, bh = 200, bx = cx - bw / 2, by = cv->h / 2 - bh / 2;
        gfx_fill_round_rect(cv, bx, by, bw, bh, 40, t->accent_bg);
        text_draw(cv, cx - text_width(a, TEXT_HEADING) / 2, by + 48, a, TEXT_HEADING, t->accent_fg);
        text_draw(cv, cx - text_width(b, TEXT_BODY) / 2, by + 118, b, TEXT_BODY, t->accent_fg);
    }
    ui_present_page(0);
}

static void rename_start(void)
{
    editing = 1;
    fresh = 1;
    wg_entry_set(&entry, name);
    entry.focused = 1;
    ui_reset(&list);                    /* the box is at the top, clear of the keyboard */
}

static void chose(int id)
{
    if (id == ID_RENAME) {
        rename_start();
    } else if (id == ID_VERSION) {
        if (++egg_taps >= EGG_TAPS) {
            egg_taps = 0;
            egg = 1;
            k86_log("settings: easter egg");
        }
    } else if (id == ID_SETUP) {
        k86_log("settings: run the setup again");
        if (!k86_setup_run())
            return;
    }
    about_draw();
}

void about_pointer(const struct k86_event *ev)
{
    struct wg_pointer p = wg_pointer_make(ev->x, ev->y, ev->buttons, ev->changed, ev->time_ms);
    if (editing) {
        wg_entry_pointer(&entry, &p);
        about_draw();
        return;
    }
    if (egg) {                          /* a touch puts it away, and does nothing else */
        if (p.down) {
            egg = 0;
            about_draw();
        }
        return;
    }
    int id = ui_pointer(&list, ev);
    if (id != UI_NONE)
        chose(id);
    else if (list.dirty)
        about_draw();
}

void about_scroll(const struct k86_event *ev)
{
    if (editing || egg)
        return;
    ui_wheel(&list, ev->id);
    if (list.dirty)
        about_draw();
}

struct ui_list *about_ui(void)
{
    return &list;
}

int about_key(const struct key_event *k)
{
    if (!editing)
        return 0;
    if (k->pressed && fresh && (k->key == KEY_BACKSPACE || (k->ascii >= 32 && k->ascii != 127))) {
        fresh = 0;
        wg_entry_set(&entry, "");
        if (k->key == KEY_BACKSPACE) {
            about_draw();
            return 1;
        }
    }
    if (k->pressed && k->key == KEY_ESC) {
        editing = 0;
    } else if (wg_entry_key(&entry, k) == WG_ENTRY_ACTIVATE) {
        if (entry.len) {
            memcpy(name, entry.text, (size_t)entry.len + 1);
            name_save();
        }
        editing = 0;
    }
    about_draw();
    return 1;
}

int about_editing(void)
{
    return editing;
}

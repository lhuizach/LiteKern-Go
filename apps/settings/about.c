/* LiteKern Go: About Phone, in the kit's cards and rows (ui.h). A little picture of the phone
 * with the wallpaper on its screen beside its name (tap to rename it), the version and
 * build, then the hardware, the software, how
 * it's doing, Run Setup Again, and who made what. Settings is a Linux program, so it reads /proc and
 * /sys itself. Tap the version seven times. Logged for the tests. */
/* Long values are cut to fit on purpose. */
#pragma GCC diagnostic ignored "-Wformat-truncation"
#include "apps/settings/about.h"
#include "apps/settings/ui.h"
#include <string.h>
#include "kernel/text.h"
#include "kernel/theme.h"
#include "kernel/widget.h"

#include <stdio.h>
#include <stdlib.h>
#include <sys/utsname.h>
#include <unistd.h>

#define LKX_GO_VERSION "1.2"
#ifndef LKX_BUILD
#define LKX_BUILD "0"
#endif
#define HEAD_H 236                      /* the picture and the name's card */
#define PHONE_W 96
#define PHONE_H 188
#define NAME_X 170                      /* the name, from the card's left */
#define NAME_FILE "phone-name.txt"
#define EGG_TAPS 7
#define THUMB_W 208
#define THUMB_H 370
#define ID_RENAME 1
#define ID_VERSION 2
#define ID_SETUP 3

static struct gfx_surface *cv;
static struct ui_list list;
static char name[48] = "Galaxy A5";
static struct wg_entry entry;
static int editing, egg_taps, egg;
static int setup_refused;               /* by the family controls */
static int fresh;                       /* renaming, nothing typed yet: the first key replaces it */
static uint32_t thumb[THUMB_W * THUMB_H];
static int have_thumb;

struct row {
    const char *label;
    char value[64];
};
static struct row hardware[6], software[4], status[3];
static int mem_used_pct;

static const struct theme *T(void) { return theme_get(); }

/* The four pixels round a point, blended by how near it is to each (wx, wy: 0..255). */
static uint32_t bilinear(uint32_t p00, uint32_t p01, uint32_t p10, uint32_t p11, int wx, int wy)
{
    uint32_t out = 0;
    for (int b = 0; b < 24; b += 8) {
        int a = (int)(p00 >> b & 255), c = (int)(p01 >> b & 255), d = (int)(p10 >> b & 255), e = (int)(p11 >> b & 255);
        int top = a * (256 - wx) + c * wx, bot = d * (256 - wx) + e * wx;
        out |= (uint32_t)((top * (256 - wy) + bot * wy) >> 16) << b;
    }
    return out;
}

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
    int nv = k86_volumes(vols, 4);
    for (int i = 0; i < nv && i < 4; i++)
        if (vols[i].supported) {
            snprintf(hardware[5].value, sizeof(hardware[5].value), "%u MB free", vols[i].free_kib / 1024);
            break;
        }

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
    setup_refused = 0;
    about_phone_name();
    gather();
    have_thumb = wallpaper && wallpaper[0] && k86_wallpaper_thumb(wallpaper, thumb, THUMB_W, THUMB_H) == 0;
    k86_log("settings: about");
}

/* --- the picture of the phone ---------------------------------------------------------------- */

static void draw_phone(struct gfx_surface *s, int x, int y)
{
    const int w = PHONE_W, h = PHONE_H;
    struct k86_time now;
    char hm[8] = "";
    /* The side keys, then the metal frame, then the black glass on it. */
    gfx_fill_round_rect(s, x + w - 2, y + 44, 4, 22, 2, 0x9a9da2);
    gfx_fill_round_rect(s, x - 2, y + 38, 4, 15, 2, 0x9a9da2);
    gfx_fill_round_rect(s, x - 2, y + 57, 4, 15, 2, 0x9a9da2);
    gfx_fill_round_rect(s, x, y, w, h, 18, 0x8d9095);
    gfx_fill_round_rect(s, x + 1, y + 1, w - 2, h - 2, 17, 0xc9ccd1);
    gfx_fill_round_rect(s, x + 4, y + 4, w - 8, h - 8, 14, 0x17181c);
    /* The screen, with the wallpaper's middle on it and the time. */
    int sx = x + 10, sy = y + 26, sw = w - 20, sh = h - 26 - 30;
    gfx_fill_rect(s, sx, sy, sw, sh, 0x0b0c10);
    if (have_thumb) {
        int crop = THUMB_W * sh / sw, top = (THUMB_H - crop) / 2;   /* the phone's screen is a little squatter */
        for (int j = 0; j < sh; j++) {
            if (sy + j < 0 || sy + j >= s->h)
                continue;           /* scrolled off */
            uint32_t *row = s->px + (size_t)(sy + j) * (size_t)s->stride + sx;
            int fy = top * 256 + j * (crop - 1) * 256 / (sh - 1), y0 = fy >> 8, wy = fy & 255;
            const uint32_t *ta = thumb + (size_t)y0 * THUMB_W, *tb = y0 + 1 < THUMB_H ? ta + THUMB_W : ta;
            for (int i = 0; i < sw; i++) {
                int fx = i * (THUMB_W - 1) * 256 / (sw - 1), x0 = fx >> 8, wx = fx & 255;
                int x1 = x0 + 1 < THUMB_W ? x0 + 1 : x0;
                row[i] = gfx_mix(0, bilinear(ta[x0], ta[x1], tb[x0], tb[x1], wx, wy), 70);   /* dimmed, as the lock screen is */
            }
        }
    }
    if (k86_time(&now) == 0)
        snprintf(hm, sizeof(hm), "%02u:%02u", now.hour, now.minute);
    text_draw(s, sx + (sw - text_width(hm, TEXT_SMALL)) / 2, sy + 12, hm, TEXT_SMALL, 0xffffff);
    /* The earpiece, the front camera and the home key. */
    gfx_fill_round_rect(s, x + w / 2 - 12, y + 13, 24, 4, 2, 0x3b3d42);
    gfx_fill_circle(s, x + w / 2 - 22, y + 15, 2, 0x2a2c33);
    gfx_fill_round_rect(s, x + w / 2 - 16, y + h - 21, 32, 10, 5, 0x3e4046);
}

/* --- the page ------------------------------------------------------------------------------ */

static void version_line(char *out, size_t room)
{
    snprintf(out, room, "LiteKern Go %s, build %s", LKX_GO_VERSION, LKX_BUILD);
}

/* The head card: the phone, and beside it the name and version, or the box the new name
 * is typed in. */
static void draw_head(struct gfx_surface *s, struct gfx_rect r, int arg, int lit)
{
    (void)arg, (void)lit;
    const struct theme *t = T();
    int x = r.x + NAME_X, room = r.w - NAME_X - UI_PAD;
    draw_phone(s, r.x + 36, r.y + 24);
    if (editing) {
        entry.r = (struct gfx_rect){ x, r.y + 70, room, t->row_h };
        entry.under = ui_card_colour();
        wg_entry_draw(s, &entry);
        return;
    }
    char ver[64];
    version_line(ver, sizeof(ver));
    text_draw_fit(s, x, r.y + 54, name, room, TEXT_HEADING, t->fg);
    text_draw_fit(s, x, r.y + 112, ver, room, TEXT_SMALL, t->fg_dim);
}

/* "Rename": its target is the name too. */
static void draw_rename(struct gfx_surface *s, struct gfx_rect r, int arg, int lit)
{
    (void)arg;
    text_draw(s, r.x, r.y + r.h - text_height(TEXT_BODY) - 8, "Rename", TEXT_BODY,
              lit ? T()->fg : T()->accent);
}

static const char *const credits[] = {
    "Made for my brother, from scratch, by hand.",
    "Built on Linux, lk2nd (msm8916-mainline),",
    "Buildroot, libcurl and OpenSSL. Type in",
    "Ubuntu Sans and DejaVu Serif. Camera",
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

static void info(const char *title, const struct row *rows, int n, int meter_row, int first_id)
{
    ui_caption(&list, title);
    for (int i = 0; i < n; i++)
        ui_add(&list, (struct ui_row){ .kind = UI_VALUE, .id = !i && first_id ? first_id : UI_NONE,
                                       .label = rows[i].label, .value = rows[i].value, .quiet = 1,
                                       .meter = i == meter_row ? (mem_used_pct > 1 ? mem_used_pct : 1) : 0 });
}

static void build(void)
{
    ui_clear(&list, cv->w);
    struct gfx_rect head = ui_block(&list, HEAD_H);
    ui_target(&list, head, UI_NONE, draw_head, 0);
    if (editing)
        ui_note(&list, "Enter to save, Back to cancel", 0);
    else
        ui_target(&list, (struct gfx_rect){ head.x + NAME_X, head.y + 40, head.w - NAME_X - UI_PAD, 164 }, ID_RENAME,
                  draw_rename, 0);
    info("This phone", hardware, 6, 4, 0);
    info("Software", software, 4, -1, ID_VERSION);
    info("Right now", status, 3, -1, 0);
    ui_gap(&list);                      /* the first-run setup, to see it again */
    ui_add(&list, (struct ui_row){ .kind = UI_ACTION, .id = ID_SETUP, .label = "Run Setup Again",
                                   .sub = setup_refused ? "Locked while family controls are on" : "Nothing is reset",
                                   .bad = setup_refused });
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
        k86_log("settings: setup refused: family controls are on");
        setup_refused = 1;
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

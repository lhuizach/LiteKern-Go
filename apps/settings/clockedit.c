/* LiteKern Go: Settings' lock screen clock editor, the Clock Style page. A live picture of
 * the lock screen (the shell draws it: SYS_LOCK_PREVIEW), and under it three tabs: the
 * clock's font, its style, and Adjust (opacity, stretch, height). Drag the clock on the
 * picture to move it. Reset is in the top bar. Changes are saved as they're made: when a
 * finger lifts, for the sliders and a drag. Logged for the tests. */
#include "apps/settings/clockedit.h"
#include "apps/settings/ui.h"
#include "kernel/string.h"
#include "kernel/text.h"
#include "kernel/theme.h"
#include "kernel/widget.h"

#define PW 360                          /* the picture: half the screen's 720x1280 */
#define PH 640
#define PY 4
#define TABS_Y 716                      /* the three tabs, and the card under them */
#define TABS_H 72
#define CARD_Y 812
#define CARD_H 280
#define GAP 14
#define CHIP_H 72
#define ROW_H 84                        /* a slider's */
#define SLIDERS 3
#define SNAP 6                          /* % from the middle that snaps to it */
#define AUTO_Y 18                       /* about where the clock sits by itself, % */
#define PREVIEW_EVERY_MS 70

static const char *const fonts[K86_CLOCK_FONTS] = { "Bold", "Light", "Thin", "Condensed", "Mono", "Serif", "Slim" };
#define STYLES 4
static const char *const styles[STYLES] = { "Standard", "Stacked", "Outline", "Glass" };
enum tab { TAB_FONT, TAB_STYLE, TAB_ADJUST, NTABS };
static const char *const tab_names[NTABS] = { "Font", "Style", "Adjust" };

static struct gfx_surface *cv;
static struct k86_lock *l;
static int active, held;                /* held: 0 none, 1 the picture, 2 opacity, 3 stretch, 4 height */
static enum tab tab;
static int moved;                       /* a finger changed something, not saved yet */
static uint32_t last_preview;
static uint32_t picture[PW * PH];

static const struct theme *T(void) { return theme_get(); }

const char *clockedit_font_name(int font)
{
    return font >= 0 && font < K86_CLOCK_FONTS ? fonts[font] : "";
}

static struct gfx_rect picture_rect(void)
{
    return (struct gfx_rect){ (cv->w - PW) / 2, PY, PW, PH };
}

static struct gfx_rect tab_rect(int i)
{
    int w = cv->w - 2 * UI_SIDE - 12;
    return (struct gfx_rect){ UI_SIDE + 6 + i * w / NTABS, TABS_Y + 6, w / NTABS, TABS_H - 12 };
}

/* The i-th chip on the card, `across` to a row. */
static struct gfx_rect chip_rect(int i, int across)
{
    int w = (cv->w - 2 * UI_SIDE - 2 * UI_PAD - (across - 1) * GAP) / across;
    return (struct gfx_rect){ UI_SIDE + UI_PAD + i % across * (w + GAP), CARD_Y + 18 + i / across * (CHIP_H + GAP),
                              w, CHIP_H };
}

static int slider_y(int k)
{
    return CARD_Y + (CARD_H - SLIDERS * ROW_H) / 2 + k * ROW_H;
}

static int track_x(void)
{
    return 230;
}

static int track_w(void)
{
    return cv->w - track_x() - UI_SIDE - UI_PAD - UI_KNOB_R;
}

static int inside(struct gfx_rect r, int x, int y)
{
    return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

static void centred(struct gfx_rect r, const char *label, uint32_t colour)
{
    text_draw(cv, r.x + (r.w - text_width(label, TEXT_BODY)) / 2, r.y + (r.h - text_height(TEXT_BODY)) / 2, label,
              TEXT_BODY, colour);
}

static void chip(struct gfx_rect r, const char *label, int on)
{
    const struct theme *t = T();
    gfx_fill_round_rect(cv, r.x, r.y, r.w, r.h, 18, on ? t->accent_bg : t->light ? 0xe8e8eb : 0x44444a);
    centred(r, label, on ? t->accent_fg : t->fg);
}

static void slider(int k, const char *label, int value, int low, int high)
{
    int cy = slider_y(k) + ROW_H / 2;
    text_draw(cv, UI_SIDE + UI_PAD, cy - text_height(TEXT_BODY) / 2, label, TEXT_BODY, T()->fg);
    ui_slider(cv, track_x(), cy, track_w(), (value - low) * 100 / (high - low), held == k + 2);
}

static void draw(void)
{
    const struct theme *t = T();
    struct gfx_rect p = picture_rect();
    struct gfx_surface pic = { picture, PW, PH, PW };
    static const char *const hint = "Drag the clock to move it";
    gfx_fill_rect(cv, 0, 0, cv->w, cv->h, ui_bg());
    gfx_blit(cv, p.x, p.y, &pic, 0, 0, PW, PH);
    gfx_round_corners(cv, p.x, p.y, p.w, p.h, 24, ui_bg());
    text_draw(cv, (cv->w - text_width(hint, TEXT_SMALL)) / 2, PY + PH + 14, hint, TEXT_SMALL, t->fg_dim);
    gfx_fill_round_rect(cv, UI_SIDE, TABS_Y, cv->w - 2 * UI_SIDE, TABS_H, TABS_H / 2, ui_card_colour());
    for (int i = 0; i < NTABS; i++) {
        struct gfx_rect r = tab_rect(i);
        if ((int)tab == i)
            gfx_fill_round_rect(cv, r.x, r.y, r.w, r.h, r.h / 2, t->accent_bg);
        centred(r, tab_names[i], (int)tab == i ? t->accent_fg : t->fg);
    }
    gfx_fill_round_rect(cv, UI_SIDE, CARD_Y, cv->w - 2 * UI_SIDE, CARD_H, UI_RADIUS, ui_card_colour());
    if (tab == TAB_FONT) {
        for (int i = 0; i < K86_CLOCK_FONTS; i++)
            chip(chip_rect(i, 3), fonts[i], l->clock_font == i);
    } else if (tab == TAB_STYLE) {
        for (int i = 0; i < STYLES; i++)
            chip(chip_rect(i, 2), styles[i], l->clock_style == i);
    } else {
        slider(0, "Opacity", l->clock_opacity, 20, 100);
        slider(1, "Stretch", l->clock_stretch, 100, 250);
        slider(2, "Height", l->clock_y < 0 ? AUTO_Y : l->clock_y, 5, 95);
    }
    ui_present_page(0);
}

static void refresh(void)
{
    last_preview = k86_uptime_ms();
    k86_lock_preview(l, picture, PW, PH);
    draw();
}

static void save(void)
{
    moved = 0;
    k86_lock_settings(l, 1);
    k86_logf("settings: clock font %d style %d opacity %d stretch %d at %d,%d", l->clock_font, l->clock_style,
             l->clock_opacity, l->clock_stretch, l->clock_x, l->clock_y);
}

void clockedit_open(struct gfx_surface *canvas, struct k86_lock *lock)
{
    struct k86_header h;
    cv = canvas;
    l = lock;
    active = 1;
    held = 0;
    tab = TAB_FONT;
    memset(&h, 0, sizeof(h));
    memcpy(h.title, "Clock", 6);
    k86_header(&h);
    ui_bar_set("Clock Style", 1);
    ui_bar_action("Reset");
    k86_log("settings: clock editor");
    k86_loading(1);
    last_preview = k86_uptime_ms();
    k86_lock_preview(l, picture, PW, PH);
    k86_loading(0);
    draw();
}

int clockedit_active(void)
{
    return active;
}

void clockedit_reset(void)
{
    l->clock_font = l->clock_style = 0;
    l->clock_opacity = l->clock_stretch = 100;
    l->clock_x = 50;
    l->clock_y = -1;
    held = 0;
    save();
    refresh();
}

static void close_it(void)
{
    if (moved)
        save();
    active = 0;
}

static int percent(int v, int low, int size)
{
    int p = (v - low) * 100 / (size > 0 ? size : 1);
    return p < 0 ? 0 : p > 100 ? 100 : p;
}

static void pointer(const struct k86_event *ev)
{
    struct wg_pointer p = wg_pointer_make(ev->x, ev->y, ev->buttons, ev->changed, ev->time_ms);
    struct gfx_rect pic = picture_rect();
    if (p.down) {
        held = inside(pic, p.x, p.y) ? 1 : 0;
        for (int k = 0; tab == TAB_ADJUST && k < SLIDERS; k++)
            if (p.y >= slider_y(k) && p.y < slider_y(k) + ROW_H && p.x >= track_x() - UI_KNOB_R - 8)
                held = k + 2;
    }
    if (held && p.held) {
        if (held == 1) {
            l->clock_x = percent(p.x, pic.x, pic.w);
            if (l->clock_x >= 50 - SNAP && l->clock_x <= 50 + SNAP)
                l->clock_x = 50;                /* the middle is easy to find */
            l->clock_y = percent(p.y, pic.y, pic.h);
        } else if (held == 2) {
            l->clock_opacity = 20 + percent(p.x, track_x(), track_w()) * 80 / 100;
        } else if (held == 3) {
            l->clock_stretch = 100 + percent(p.x, track_x(), track_w()) * 150 / 100;
        } else {
            l->clock_y = 5 + percent(p.x, track_x(), track_w()) * 90 / 100;
        }
        moved = 1;
        if (k86_uptime_ms() - last_preview >= PREVIEW_EVERY_MS)
            refresh();
        return;
    }
    if (held) {                         /* let go */
        held = 0;
        save();
        refresh();
        return;
    }
    if (!p.up)
        return;
    for (int i = 0; i < NTABS; i++)
        if (inside(tab_rect(i), p.x, p.y)) {
            tab = (enum tab)i;
            draw();
            return;
        }
    for (int i = 0; tab == TAB_FONT && i < K86_CLOCK_FONTS; i++)
        if (inside(chip_rect(i, 3), p.x, p.y)) {
            l->clock_font = i;
            save();
            refresh();
            return;
        }
    for (int i = 0; tab == TAB_STYLE && i < STYLES; i++)
        if (inside(chip_rect(i, 2), p.x, p.y)) {
            l->clock_style = i;
            save();
            refresh();
            return;
        }
}

int clockedit_event(const struct k86_event *ev)
{
    switch (ev->type) {
    case K86_EVENT_POINTER:
        pointer(ev);
        break;
    case K86_EVENT_KEY:
        if (ev->key.pressed && ev->key.key == KEY_ESC) {
            close_it();
            return 1;
        }
        break;
    case K86_EVENT_RESIZE:
    case K86_EVENT_THEME:
        draw();
        break;
    default:
        break;
    }
    return 0;
}

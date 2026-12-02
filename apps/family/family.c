/* LiteKern Go — Family, phase 1 (docs/FAMILY-PLAN.md): screen time.
 *
 * Today's total, a bar chart of the last 7 days and today per app. The shell counts it
 * (kernel/family.c); this only asks for the numbers (k86_family, SYS_FAMILY) every two
 * seconds and shows them. It can't change anything, and it is always open to the one who
 * carries the phone. No title bar of the shell's: its own, from Settings' kit
 * (apps/settings/ui.c). Logged for the tests: "user: family: ...". */
#include "apps/settings/ui.h"
#include "kernel/string.h"
#include "kernel/text.h"
#include "kernel/theme.h"
#include "sdk/kern86.h"

#define REFRESH_MS 2000
#define TICK_MS 16
#define CHART_H 360
#define HEAD_H 220
#define MAX_ROWS 30
#define ID_APP0 100

static struct k86_window win;
static struct gfx_surface whole, canvas;
static struct ui_list list;
static struct k86_family fam, shown;
static int have;                                /* fam holds a report */
static char row_value[MAX_ROWS][24];

static char *put(char *p, const char *s)
{
    while (*s)
        *p++ = *s++;
    *p = '\0';
    return p;
}

static char *putn(char *p, uint32_t v)
{
    char t[12];
    int n = 0;
    do
        t[n++] = (char)('0' + v % 10);
    while (v /= 10);
    while (n)
        *p++ = t[--n];
    *p = '\0';
    return p;
}

/* "2 h 14 min", "14 min", "45 s". */
static void long_time(char *out, uint32_t s)
{
    char *p = out;
    if (s >= 3600) {
        p = putn(p, s / 3600);
        p = put(p, " h ");
        p = putn(p, s % 3600 / 60);
        put(p, " min");
    } else if (s >= 60) {
        p = putn(p, s / 60);
        put(p, " min");
    } else {
        p = putn(p, s);
        put(p, " s");
    }
}

/* Over a bar: "45m", "2.2h". */
static void short_time(char *out, uint32_t s)
{
    char *p = out;
    if (s < 3600) {
        p = putn(p, (s + 30) / 60);
        put(p, "m");
    } else {
        uint32_t tenths = (s + 180) / 360;
        p = putn(p, tenths / 10);
        *p++ = '.';
        p = putn(p, tenths % 10);
        put(p, "h");
    }
}

static void centred(struct gfx_surface *s, struct gfx_rect r, int y, const char *text, enum text_style st, uint32_t colour)
{
    int w = text_width(text, st), room = r.w - 2 * UI_PAD;
    text_draw_fit(s, r.x + (w < room ? (r.w - w) / 2 : UI_PAD), y, text, room, st, colour);
}

static void draw_head(struct gfx_surface *s, struct gfx_rect r, int arg, int lit)
{
    (void)arg, (void)lit;
    const struct theme *t = theme_get();
    char big[24], line[64];
    long_time(big, fam.today_s);
    centred(s, r, r.y + 36, "Today", TEXT_SMALL, t->fg_dim);
    centred(s, r, r.y + 76, big, TEXT_LARGE, t->fg);
    if (!fam.counting) {
        centred(s, r, r.y + 168, "Waiting for the phone's date", TEXT_SMALL, t->fg_dim);
        return;
    }
    char y[24];
    if (fam.day_s[K86_FAMILY_DAYS - 2])
        long_time(y, fam.day_s[K86_FAMILY_DAYS - 2]);
    else
        put(y, "none");
    char *p = put(line, "Yesterday: ");
    put(p, y);
    centred(s, r, r.y + 168, line, TEXT_SMALL, t->fg_dim);
}

static void draw_chart(struct gfx_surface *s, struct gfx_rect r, int arg, int lit)
{
    (void)arg, (void)lit;
    static const char *const names[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
    const struct theme *t = theme_get();
    uint32_t max = 3600;                        /* the scale is an hour at least */
    for (int i = 0; i < K86_FAMILY_DAYS; i++)
        if (fam.day_s[i] > max)
            max = fam.day_s[i];
    int left = r.x + UI_PAD, w = r.w - 2 * UI_PAD, slot = w / K86_FAMILY_DAYS;
    int top = r.y + 76, base = r.y + r.h - 64, room = base - top;
    text_draw(s, r.x + UI_PAD, r.y + 24, "Last 7 days", TEXT_SMALL, t->fg_dim);
    gfx_fill_rect(s, left, base, w, 2, t->light ? 0xe4e4e7 : 0x44444a);
    for (int i = 0; i < K86_FAMILY_DAYS; i++) {
        int today = i == K86_FAMILY_DAYS - 1;
        int h = (int)((uint64_t)fam.day_s[i] * (uint64_t)room / max);
        if (fam.day_s[i] && h < 8)
            h = 8;
        int bw = slot - 24, x = left + i * slot + 12;
        if (h)
            gfx_fill_round_rect(s, x, base - h, bw, h, 10, today ? t->accent_bg : (t->light ? 0xb9c4d6 : 0x5a6272));
        char v[12];
        short_time(v, fam.day_s[i]);
        int vw = text_width(v, TEXT_SMALL);
        if (fam.day_s[i])
            text_draw(s, x + (bw - vw) / 2, base - h - 34, v, TEXT_SMALL, today ? t->fg : t->fg_dim);
        const char *n = names[fam.weekday[i] % 7];
        int nw = text_width(n, TEXT_SMALL);
        text_draw(s, x + (bw - nw) / 2, base + 14, n, TEXT_SMALL, today ? t->fg : t->fg_dim);
    }
}

static void build(void)
{
    ui_clear(&list, canvas.w);
    struct gfx_rect head = ui_block(&list, HEAD_H);
    ui_target(&list, head, UI_NONE, draw_head, 0);
    ui_gap(&list);
    struct gfx_rect chart = ui_block(&list, CHART_H);
    ui_target(&list, chart, UI_NONE, draw_chart, 0);
    ui_gap(&list);
    if (fam.napps) {
        ui_caption(&list, "Today, by app");
        int n = fam.napps < MAX_ROWS ? fam.napps : MAX_ROWS;
        uint32_t top = fam.app[0].seconds ? fam.app[0].seconds : 1;
        for (int i = 0; i < n; i++) {
            long_time(row_value[i], fam.app[i].seconds);
            int pct = (int)((uint64_t)fam.app[i].seconds * 100 / top);
            ui_add(&list, (struct ui_row){ .kind = UI_VALUE, .id = ID_APP0 + i, .label = fam.app[i].name,
                                           .value = row_value[i], .meter = pct < 1 ? 1 : pct, .quiet = 1 });
        }
    } else {
        ui_caption(&list, fam.counting ? "No app used yet today." : "Nothing is counted until the phone knows the date.");
    }
    ui_note(&list, "Counts the time the screen is on and unlocked.", 0);
    ui_note(&list, "Apps in the background aren" TEXT_RSQUO "t counted.", 0);
}

static void draw(void)
{
    build();
    ui_draw(&list, &canvas);
    ui_present_page(0);
}

static int refresh(void)
{
    struct k86_family f;
    if (k86_family(&f))
        return 0;
    int changed = !have || memcmp(&f, &fam, sizeof(f)) != 0;
    fam = f;
    have = 1;
    return changed;
}

static void resize(int w, int h)
{
    whole.w = w;
    whole.h = h;
    ui_bind(&whole);
    canvas = ui_body();
}

static void log_state(void)
{
    k86_logf("family: today %u s, %d app%s", fam.today_s, fam.napps, fam.napps == 1 ? "" : "s");
}

int main(void)
{
    if (k86_window_open(&win))
        return 1;
    whole = (struct gfx_surface){ win.canvas, win.w, win.h, win.stride };
    k86_window_bare(1);                         /* no header bar of the shell's: ui.c draws ours */
    resize(win.w, win.h);
    ui_bar_set("Family", 1);
    ui_reset(&list);
    refresh();
    shown = fam;
    draw();
    log_state();
    k86_timer_set(REFRESH_MS);
    for (;;) {
        struct k86_event ev;
        if (k86_wait_event(&ev))
            return 1;
        switch (ev.type) {
        case K86_EVENT_POINTER: {
            enum ui_tapped tapped;
            if (ui_bar_pointer(&ev, &tapped)) {
                if (tapped == UI_TAPPED_BACK)
                    return 0;
                break;
            }
            ev.y -= UI_BAR_H;
            ui_pointer(&list, &ev);
            if (list.dirty || ui_gliding(&list)) {
                draw();
                k86_timer_set(ui_gliding(&list) ? TICK_MS : REFRESH_MS);
            }
            break;
        }
        case K86_EVENT_SCROLL:
            ev.y -= UI_BAR_H;
            ui_wheel(&list, ev.id);
            if (list.dirty)
                draw();
            break;
        case K86_EVENT_KEY:
            if (ev.key.pressed && ev.key.key == KEY_ESC)
                return 0;
            break;
        case K86_EVENT_TIMER:
            if (ui_gliding(&list)) {
                ui_tick(&list, k86_uptime_ms());
                draw();
                if (!ui_gliding(&list))
                    k86_timer_set(REFRESH_MS);
            } else if (refresh()) {
                draw();
                if (fam.today_s != shown.today_s) {
                    shown = fam;
                    log_state();
                }
            }
            break;
        case K86_EVENT_THEME:
            draw();
            break;
        case K86_EVENT_RESIZE:
            resize(ev.x, ev.y);
            draw();
            break;
        case K86_EVENT_CLOSE:
            return 0;
        default:
            break;
        }
    }
}

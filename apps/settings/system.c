/* LiteKern Go — Settings: the Battery and Date and time pages
 * (kernel/machine.h), in the kit's cards and rows (ui.h).
 *
 * Battery: how full, big, with a bar (red when it's low), what it's doing, and
 * how long is left; refreshed every 2 s while it shows. Date and time: the
 * time and date now, then the time zones, a tick on the chosen one; a tap picks
 * one and the clock follows at once. What the machine can't do (no battery
 * driver, the computer's own clock) is said instead. The brightness is on the
 * Display page (settings.c). Actions are logged ("user: settings: system
 * ...") for the tests. */
#include "kernel/errno.h"
#include "apps/settings/system.h"
#include "kernel/string.h"
#include "kernel/text.h"
#include "kernel/theme.h"
#include "kernel/timezones.h"

#define BATTERY_H 320
#define CLOCK_H 200
#define LOW 10                          /* %: the bar turns red, unless it's on the charger */

static struct gfx_surface *c;
static struct k86_machine m;
static struct k86_time now;
static struct ui_list list;
static int which;                       /* SYSTEM_BATTERY or SYSTEM_TIME */
static char status[96];

static void copy(char *dst, const char *src, int size)
{
    int n = 0;
    for (; src[n] && n < size - 1; n++)
        dst[n] = src[n];
    dst[n] = '\0';
}

static void append(char *dst, const char *src, int size)
{
    int n = (int)strlen(dst);
    copy(dst + n, src, size - n);
}

static void append_int(char *dst, int v, int size)
{
    char d[12], r[12];
    int n = 0;
    if (v < 0) {
        append(dst, "-", size);
        v = -v;
    }
    do
        d[n++] = (char)('0' + v % 10);
    while ((v /= 10) && n < 11);
    for (int i = 0; i < n; i++)
        r[i] = d[n - 1 - i];
    r[n] = '\0';
    append(dst, r, size);
}

/* "72%, on battery" and "Empty in 3 h 10 min" (empty if unknown). */
void system_battery_lines(const struct k86_machine *mm, char *a, char *b, int size)
{
    a[0] = b[0] = '\0';
    if (mm->battery < 0) {
        copy(a, "No battery found.", size);
        return;
    }
    append_int(a, mm->battery, size);
    append(a, mm->charging == K86_BATTERY_CHARGING ? "%, charging"
              : mm->charging == K86_BATTERY_FULL ? "%, on the charger" : "%, on battery", size);
    if (mm->minutes >= 0) {
        copy(b, mm->charging == K86_BATTERY_CHARGING ? "Full in " : "Empty in ", size);
        if (mm->minutes >= 60) {
            append_int(b, mm->minutes / 60, size);
            append(b, " h ", size);
        }
        append_int(b, mm->minutes % 60, size);
        append(b, " min", size);
    }
}

static void centred(struct gfx_surface *s, struct gfx_rect r, int y, const char *text, enum text_style st,
                    uint32_t colour)
{
    int w = text_width(text, st), room = r.w - 2 * UI_PAD;
    text_draw_fit(s, r.x + (w < room ? (r.w - w) / 2 : UI_PAD), y, text, room, st, colour);
}

/* --- Battery --------------------------------------------------------------------------------- */

static void draw_battery(struct gfx_surface *s, struct gfx_rect r, int arg, int lit)
{
    (void)arg, (void)lit;
    const struct theme *t = theme_get();
    int low = m.battery <= LOW && m.charging == K86_BATTERY_DISCHARGING;
    char pct[8] = "";
    append_int(pct, m.battery, sizeof(pct));
    append(pct, "%", sizeof(pct));
    centred(s, r, r.y + 40, pct, TEXT_LARGE, low ? t->destructive : t->fg);
    centred(s, r, r.y + 136, m.charging == K86_BATTERY_CHARGING ? "Charging"
                             : m.charging == K86_BATTERY_FULL ? "On the charger" : "On battery", TEXT_BODY, t->fg_dim);
    int x = r.x + 48, w = r.w - 96, y = r.y + 216, fw = w * m.battery / 100;
    gfx_fill_round_rect(s, x, y, w, 48, 18, t->light ? 0xe2e2e6 : 0x47474d);
    if (m.battery > 0)
        gfx_fill_round_rect(s, x, y, fw > 36 ? fw : 36, 48, 18, low ? t->destructive_bg : 0x3a944a);
}

static void battery_build(void)
{
    static char a[96], b[96];
    if (m.battery < 0) {
        ui_caption(&list, "No battery found.");
        return;
    }
    struct gfx_rect card = ui_block(&list, BATTERY_H);
    ui_target(&list, card, UI_NONE, draw_battery, 0);
    system_battery_lines(&m, a, b, sizeof(a));
    int charging = m.charging == K86_BATTERY_CHARGING;
    const char *label = charging ? "Full in" : "Empty in";
    if (b[0])
        ui_add(&list, (struct ui_row){ .kind = UI_VALUE, .id = UI_NONE, .label = label,
                                       .value = b + strlen(label) + 1 });
    else if (m.charging != K86_BATTERY_FULL)    /* the phone works it out from the percentage, in a few minutes */
        ui_add(&list, (struct ui_row){ .kind = UI_VALUE, .id = UI_NONE, .label = label, .value = "Working it out" });
}

/* --- Date and Time ---------------------------------------------------------------------------- */

static void draw_clock(struct gfx_surface *s, struct gfx_rect r, int arg, int lit)
{
    (void)arg, (void)lit;
    const struct theme *t = theme_get();
    static const char *const days[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday",
                                        "Saturday" };
    static const char *const months[] = { "January", "February", "March", "April", "May", "June", "July",
                                          "August", "September", "October", "November", "December" };
    char hm[6] = { (char)('0' + now.hour / 10), (char)('0' + now.hour % 10), ':',
                   (char)('0' + now.minute / 10), (char)('0' + now.minute % 10), '\0' };
    char date[96] = "";
    if (now.month >= 1 && now.month <= 12) {
        copy(date, days[now.weekday % 7], sizeof(date));
        append(date, " ", sizeof(date));
        append_int(date, now.day, sizeof(date));
        append(date, " ", sizeof(date));
        append(date, months[now.month - 1], sizeof(date));
        if (m.timezone >= 0) {
            append(date, ", ", sizeof(date));
            append(date, lkx_zones[m.timezone].name, sizeof(date));
        }
        centred(s, r, r.y + 36, hm, TEXT_LARGE, t->fg);
        centred(s, r, r.y + 132, date, TEXT_SMALL, t->fg_dim);
    }
}

static void time_build(void)
{
    struct gfx_rect card = ui_block(&list, CLOCK_H);
    ui_target(&list, card, UI_NONE, draw_clock, 0);
    if (m.timezone < 0) {
        ui_caption(&list, "The clock shows the computer's own time.");
        return;
    }
    ui_caption(&list, "Time zone");
    for (int i = 0; i < LKX_ZONES; i++)
        ui_add(&list, (struct ui_row){ .kind = UI_CHOICE, .id = i, .label = lkx_zones[i].name,
                                       .on = i == m.timezone });
    if (status[0])
        ui_note(&list, status, 1);
}

/* --- both ------------------------------------------------------------------------------------- */

static void build(void)
{
    ui_clear(&list, c->w);
    if (which == SYSTEM_BATTERY)
        battery_build();
    else
        time_build();
}

void system_page_draw(void)
{
    build();
    ui_draw(&list, c);
    ui_present_page(0);
}

static void reload(void)
{
    k86_machine(&m);
    memset(&now, 0, sizeof(now));
    k86_time(&now);
}

void system_page_open(struct gfx_surface *canvas, int page)
{
    c = canvas;
    which = page;
    status[0] = '\0';
    ui_reset(&list);
    reload();
    if (which == SYSTEM_TIME && m.timezone >= 0) {
        build();
        ui_show(&list, m.timezone, c->h);   /* the chosen one in sight */
    }
    system_page_draw();
}

struct ui_list *system_page_ui(void)
{
    return &list;
}

/* Drawn again only if something it shows has changed. */
void system_page_tick(void)
{
    struct k86_machine before = m;
    int minute = now.minute;
    reload();
    if (memcmp(&before, &m, sizeof(m)) || (which == SYSTEM_TIME && minute != now.minute))
        system_page_draw();
}

static void set_zone(int z)
{
    int err = k86_timezone_set(z);
    k86_logf("settings: system time zone %s: %s", lkx_zones[z].name, err ? "refused" : "set");
    copy(status, err == -EPERM ? "Locked while family controls are on." : err ? "That didn't work." : "",
         sizeof(status));
    reload();
    system_page_draw();
}

/* A row was chosen, or none (then redraw if it changed). Only the zones are rows to tap. */
static void chose(int id)
{
    if (id != UI_NONE && which == SYSTEM_TIME && id != m.timezone)
        set_zone(id);
    else if (list.dirty || id != UI_NONE)
        system_page_draw();
}

void system_page_pointer(const struct k86_event *ev)
{
    chose(ui_pointer(&list, ev));
}

void system_page_scroll(const struct k86_event *ev)
{
    ui_wheel(&list, ev->id);
    if (list.dirty)
        system_page_draw();
}

void system_page_key(const struct key_event *k)
{
    chose(ui_key(&list, k));
}

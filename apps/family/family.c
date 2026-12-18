/* LiteKern Go — Family (docs/FAMILY-PLAN.md): screen time, and the parents' controls.
 *
 * Anyone who carries the phone can open it: today's total, a bar chart of the last 7 days, today
 * per app, the time left and the rules ("Rules"). "Parent controls" asks for the parents' PIN and
 * then changes them: on or off, lock now, more time today, a daily limit and a bedtime per
 * weekday, the games together, each app, and websites. The shell counts, keeps the rules and enforces them
 * (kernel/family.c, kernel/famrules.c); this only asks (k86_family) and sends changes with the PIN
 * (k86_family_ctl), which the shell checks every time. The PIN is forgotten on leaving the parents'
 * pages, when another app comes to the front, when the phone locks and after two minutes alone.
 *
 * No title bar of the shell's: its own, from the apps' kit (sdk/ui.c). Logged for the
 * tests: "user: family: ...". */
#include "sdk/ui.h"
#include "kernel/errno.h"
#include "kernel/string.h"
#include "kernel/text.h"
#include "kernel/theme.h"
#include "kernel/widget.h"
#include "sdk/kern86.h"

#define REFRESH_MS 2000
#define TICK_MS 16
#define IDLE_MS 120000          /* the parents' pages, left alone */
#define CHART_H 360
#define HEAD_H 220
#define KEY_H 128
#define ENTRY_H 128
#define MAX_ROWS 24
#define PIN_MIN 6
#define PIN_MAX 12

enum view { V_MAIN, V_RULES, V_PIN, V_PARENT, V_DAYS, V_LIMIT, V_BEDS, V_BED, V_APPS, V_APP, V_LINK, V_WEB, V_SITES, V_SITE, V_ADD };
enum purpose { P_LOGIN, P_NEW, P_AGAIN };

enum id {
    ID_RULES = 1, ID_PARENT, ID_ON, ID_LOCK, ID_MORE15, ID_MORE30, ID_MORE60, ID_NOMORE, ID_DAYS, ID_BEDS,
    ID_GAMES, ID_APPS, ID_PIN, ID_PHONES, ID_CODE, ID_UNLINK,
    ID_NONE_LIMIT, ID_UP, ID_DOWN, ID_UPH, ID_DOWNH,
    ID_BED_ON, ID_START_UP, ID_START_DOWN, ID_END_UP, ID_END_DOWN,
    ID_ALLOWED, ID_ALWAYS, ID_BLOCKED,
    ID_WEB, ID_WEB_ALL, ID_WEB_BLOCK, ID_WEB_ONLY,  /* these three in K86_FAM_WEB_* order */
    ID_ADULT, ID_SITES, ID_ADD, ID_REMOVE,
    ID_ROW = 100,               /* + a weekday (7: every day) or an app */
    ID_KEY = 200,               /* + a digit; 10: delete, 11: done */
};

#define ALL_DAYS 7
#define GAMES 8                 /* V_LIMIT's other thing to set */

static struct k86_window win;
static struct gfx_surface whole, canvas;
static struct ui_list list;
static struct k86_family fam;
static struct k86_family_ctl ctl;               /* how the rules stand, and what a change sends */
static int have_ctl;
static enum view view;
static enum purpose purpose;
static char pin[PIN_MAX + 1];                   /* the parents', while their pages are open */
static char typed[PIN_MAX + 1], first[PIN_MAX + 1];
static int changing;                            /* a new PIN for an old one */
static char message[64];
static int message_bad;
static int which;                               /* V_LIMIT, V_BED: a weekday, ALL_DAYS or GAMES */
static char app_name[32];                       /* V_APP's */
static char site_name[K86_FAM_SITE_MAX];        /* V_SITE's */
static struct wg_entry entry;                   /* V_ADD's text box */
static uint32_t session, touched_ms, shown_today;

/* Text that has to last as long as the list: rebuilt with it. */
static char pool[4096];
static int pooled;

static char *keep(const char *s)
{
    char *p = pool + pooled;
    while (*s && pooled < (int)sizeof(pool) - 1)
        pool[pooled++] = *s++;
    pool[pooled] = '\0';
    if (pooled < (int)sizeof(pool) - 1)
        pooled++;
    return p;
}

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

/* A limit in minutes: "No limit", "None at all", "45 min", "2 h", "1 h 30 min". */
static const char *limit_words(int min)
{
    char t[32], *p = t;
    if (min < 0)
        return "No limit";
    if (!min)
        return "No time";
    if (min >= 60) {
        p = putn(p, (uint32_t)min / 60);
        p = put(p, " h");
        if (min % 60)
            p = put(p, " ");
    }
    if (min % 60) {
        p = putn(p, (uint32_t)min % 60);
        put(p, " min");
    }
    return keep(t);
}

static char *put_clock(char *p, int min)
{
    p = putn(p, (uint32_t)min / 60);
    *p++ = ':';
    *p++ = (char)('0' + min % 60 / 10);
    *p++ = (char)('0' + min % 10);
    *p = '\0';
    return p;
}

static const char *clock_words(int min)
{
    char t[8];
    put_clock(t, min);
    return keep(t);
}

static const char *bed_words(int day, const char *before)
{
    char t[40], *p = t;
    if (!ctl.bed_on[day])
        return before[0] ? "No bedtime" : "Off";
    p = put(p, before);
    p = put_clock(p, ctl.bed_start[day]);
    p = put(p, " " TEXT_EN_DASH " ");
    put_clock(p, ctl.bed_end[day]);
    return keep(t);
}

static const char *const day_name[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday",
                                         "Saturday" };
static const int week[7] = { 1, 2, 3, 4, 5, 6, 0 };     /* listed from Monday */

/* How the phone stands, in a few words. */
static const char *standing(void)
{
    if (!ctl.on)
        return "Off";
    switch (ctl.locked) {
    case K86_FAM_LOCKNOW: return "Locked";
    case K86_FAM_BEDTIME: return "Bedtime";
    case K86_FAM_DAILY:   return "Used up";
    default:              break;
    }
    if (ctl.left_s < 0)
        return "No limit";
    char t[32];
    long_time(t, (uint32_t)ctl.left_s);
    return keep(t);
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

/* --- the pages -------------------------------------------------------------------------------- */

static void add(enum ui_kind kind, int id, const char *label, const char *value, const char *sub, int on)
{
    ui_add(&list, (struct ui_row){ .kind = kind, .id = id, .label = label, .value = value, .sub = sub, .on = on,
                                   .quiet = kind == UI_VALUE });
}

/* Which of the two lists the website mode goes by. */
static int web_list(void)
{
    return ctl.web_mode == K86_FAM_WEB_ONLY ? K86_FAM_LIST_ONLY : K86_FAM_LIST_BLOCK;
}

static const char *web_words(void)
{
    return ctl.web_mode == K86_FAM_WEB_ONLY ? "Only listed" : ctl.web_mode == K86_FAM_WEB_BLOCK ? "Block list"
                                                                                              : "No limits";
}

static void closed_note(void)
{
    if (ctl.on && ctl.web_mode && !ctl.web_filter) {
        ui_note(&list, "Browser and Class Charts stay closed: this", 1);
        ui_note(&list, "phone can" TEXT_RSQUO "t filter websites yet.", 1);
    }
}

static void build_main(void)
{
    ui_target(&list, ui_block(&list, HEAD_H), UI_NONE, draw_head, 0);
    ui_gap(&list);
    if (have_ctl) {
        if (ctl.on)
            add(UI_VALUE, 0, "Time left", standing(), 0, 0);
        if (ctl.has_pin)
            add(UI_NAV, ID_RULES, "Rules", 0, 0, 0);
        add(UI_NAV, ID_PARENT, "Parent controls", !ctl.has_pin ? "Set up" : ctl.on ? "On" : "Off", 0, 0);
        ui_gap(&list);
    }
    ui_target(&list, ui_block(&list, CHART_H), UI_NONE, draw_chart, 0);
    ui_gap(&list);
    if (fam.napps) {
        ui_caption(&list, "Today, by app");
        int n = fam.napps < MAX_ROWS ? fam.napps : MAX_ROWS;
        uint32_t top = fam.app[0].seconds ? fam.app[0].seconds : 1;
        for (int i = 0; i < n; i++) {
            char t[24];
            long_time(t, fam.app[i].seconds);
            int pct = (int)((uint64_t)fam.app[i].seconds * 100 / top);
            ui_add(&list, (struct ui_row){ .kind = UI_VALUE, .id = ID_ROW + i, .label = fam.app[i].name,
                                           .value = keep(t), .meter = pct < 1 ? 1 : pct, .quiet = 1 });
        }
    } else {
        ui_caption(&list, fam.counting ? "No app used yet today." : "Nothing is counted until the phone knows the date.");
    }
    ui_note(&list, "Counts the time the screen is on and unlocked.", 0);
    ui_note(&list, "Apps in the background aren" TEXT_RSQUO "t counted.", 0);
}

static const char *mode_words(const struct k86_family_rule *a)
{
    if (a->mode == K86_FAM_BLOCKED)
        return "Blocked";
    if (a->mode == K86_FAM_ALWAYS)
        return "Always open";
    if (a->limit_min >= 0)
        return limit_words(a->limit_min);
    return "Allowed";
}

static void build_rules(void)
{
    if (!ctl.on) {
        ui_caption(&list, "The controls are off.");
    } else {
        add(UI_VALUE, 0, "Time left", standing(), 0, 0);
        if (ctl.bonus_s) {
            char t[24];
            long_time(t, (uint32_t)ctl.bonus_s);
            add(UI_VALUE, 0, "Extra time", keep(t), 0, 0);
        }
        if (!ctl.date_known)
            ui_note(&list, "No date yet: bedtime waits for it.", 1);
    }
    ui_caption(&list, "Screen time a day, and bedtime");
    for (int i = 0; i < 7; i++) {
        int d = week[i];
        add(UI_VALUE, 0, day_name[d], limit_words(ctl.day_limit[d]), bed_words(d, "Bedtime "), 0);
    }
    ui_caption(&list, "Apps");
    add(UI_VALUE, 0, "Games, together", limit_words(ctl.games_limit), 0, 0);
    int shown = 0;
    for (int i = 0; i < ctl.napps && shown < 20; i++)
        if (ctl.rules[i].mode != K86_FAM_NORMAL || ctl.rules[i].limit_min >= 0) {
            add(UI_VALUE, 0, ctl.rules[i].name, mode_words(&ctl.rules[i]), 0, 0);
            shown++;
        }
    ui_note(&list, "Clock and Family are always open.", 0);
    ui_caption(&list, "Websites");
    add(UI_VALUE, 0, "Websites", web_words(), 0, 0);
    add(UI_VALUE, 0, "Adult sites", ctl.web_dns ? "Blocked" : "Not blocked", 0, 0);
    if (ctl.web_mode)
        for (int i = 0; i < ctl.nsites[web_list()] && i < 12; i++)
            add(UI_VALUE, 0, ctl.sites[web_list()][i], ctl.web_mode == K86_FAM_WEB_ONLY ? "Allowed" : "Blocked", 0, 0);
    closed_note();
    if (ctl.nparents) {
        char t[8];
        putn(t, (uint32_t)ctl.nparents);
        add(UI_VALUE, 0, "Parents" TEXT_RSQUO " phones linked", keep(t), 0, 0);
        ui_note(&list, "They see this and can change it from anywhere.", 0);
    }
    ui_caption(&list, "What your parents see");
    ui_note(&list, "How long the phone and each app were used.", 0);
    ui_note(&list, "Not your messages, typing, pictures or pages.", 0);
}

static void draw_dots(struct gfx_surface *s, struct gfx_rect r, int arg, int lit)
{
    (void)arg, (void)lit;
    const struct theme *t = theme_get();
    const char *title = purpose == P_LOGIN ? "Parent PIN" : purpose == P_NEW ? "New parent PIN" : "Type it again";
    centred(s, r, r.y + 28, title, TEXT_BOLD, t->fg);
    int n = (int)strlen(typed), x = r.x + r.w / 2 - (n - 1) * 20;
    for (int i = 0; i < n; i++)
        ui_disc(s, x + i * 40, r.y + 104, 11, t->fg);
    if (!n)
        centred(s, r, r.y + 88, "6 to 12 digits", TEXT_SMALL, t->fg_dim);
    if (message[0])
        centred(s, r, r.y + 148, message, TEXT_SMALL, message_bad ? t->destructive : t->fg_dim);
}

static void draw_key(struct gfx_surface *s, struct gfx_rect r, int k, int lit)
{
    const struct theme *t = theme_get();
    uint32_t back = lit ? ui_lit_colour() : ui_card_colour();
    if (k == 11 && !lit && strlen(typed) >= PIN_MIN)
        back = t->accent_bg;
    gfx_fill_round_rect(s, r.x + 6, r.y + 6, r.w - 12, r.h - 12, 28, back);
    char d[2] = { (char)('0' + k % 10), '\0' };
    const char *label = k == 10 ? "Delete" : k == 11 ? "OK" : d;
    enum text_style st = k < 10 ? TEXT_HEADING : TEXT_BOLD;
    uint32_t fg = k == 11 && strlen(typed) >= PIN_MIN && !lit ? t->accent_fg : t->fg;
    text_draw(s, r.x + (r.w - text_width(label, st)) / 2, r.y + (r.h - text_height(st)) / 2, label, st, fg);
}

static void build_pin(void)
{
    ui_target(&list, ui_block(&list, 200), UI_NONE, draw_dots, 0);
    struct gfx_rect pad = ui_space(&list, 4 * KEY_H);
    static const int keys[12] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 0, 11 };
    int x = pad.x + UI_SIDE, w = (pad.w - 2 * UI_SIDE) / 3;
    for (int i = 0; i < 12; i++)
        ui_target(&list, (struct gfx_rect){ x + i % 3 * w, pad.y + i / 3 * KEY_H, w, KEY_H }, ID_KEY + keys[i],
                  draw_key, keys[i]);
    if (purpose == P_NEW && !changing) {
        ui_note(&list, "Setting a PIN turns the controls on.", 0);
        ui_note(&list, "Keep it from the one who uses the phone.", 0);
    }
}

static void build_parent(void)
{
    ui_add(&list, (struct ui_row){ .kind = UI_SWITCH, .id = ID_ON, .label = "Controls", .on = ctl.on });
    if (ctl.on) {
        ui_add(&list, (struct ui_row){ .kind = UI_SWITCH, .id = ID_LOCK, .label = "Lock now", .on = ctl.lock_now });
        ui_caption(&list, "Today");
        add(UI_VALUE, 0, "Time left", standing(), 0, 0);
        if (ctl.bonus_s) {
            char t[24];
            long_time(t, (uint32_t)ctl.bonus_s);
            add(UI_VALUE, 0, "Extra time", keep(t), 0, 0);
        }
        add(UI_ACTION, ID_MORE15, "15 minutes more", 0, 0, 0);
        add(UI_ACTION, ID_MORE30, "30 minutes more", 0, 0, 0);
        add(UI_ACTION, ID_MORE60, "1 hour more", 0, 0, 0);
        if (ctl.bonus_s)
            add(UI_DANGER, ID_NOMORE, "Take the extra time back", 0, 0, 0);
    }
    ui_caption(&list, "Rules");
    add(UI_NAV, ID_DAYS, "Daily limit", 0, 0, 0);
    add(UI_NAV, ID_BEDS, "Bedtime", 0, 0, 0);
    add(UI_NAV, ID_GAMES, "Games, together", limit_words(ctl.games_limit), 0, 0);
    add(UI_NAV, ID_APPS, "Apps", 0, 0, 0);
    add(UI_NAV, ID_WEB, "Websites", web_words(), 0, 0);
    ui_gap(&list);
    add(UI_NAV, ID_PHONES, "Parents" TEXT_RSQUO " phones", ctl.link == K86_LINK_LINKED ? "Linked" : "None", 0, 0);
    add(UI_ACTION, ID_PIN, "Change PIN", 0, 0, 0);
    if (message[0])
        ui_note(&list, message, message_bad);
    ui_note(&list, "While on, the time zone is locked.", 0);
}

static void build_days(int beds)
{
    add(UI_NAV, ID_ROW + ALL_DAYS, "Every day", 0, "Sets all seven", 0);
    ui_gap(&list);
    for (int i = 0; i < 7; i++) {
        int d = week[i];
        add(UI_NAV, ID_ROW + d, day_name[d], beds ? bed_words(d, "") : limit_words(ctl.day_limit[d]), 0, 0);
    }
    ui_note(&list, beds ? "A bedtime that ends earlier ends next morning." : "Screen time, all apps together.", 0);
}

static int limit_now(void)
{
    return which == GAMES ? ctl.games_limit : ctl.day_limit[which == ALL_DAYS ? 1 : which];
}

static void add_steps(int min)
{
    add(UI_CHOICE, ID_NONE_LIMIT, "No limit", 0, 0, min < 0);
    add(UI_ACTION, ID_UP, "15 minutes more", 0, 0, 0);
    add(UI_ACTION, ID_DOWN, "15 minutes less", 0, 0, 0);
    add(UI_ACTION, ID_UPH, "1 hour more", 0, 0, 0);
    add(UI_ACTION, ID_DOWNH, "1 hour less", 0, 0, 0);
}

static void build_limit(void)
{
    ui_caption(&list, which == GAMES ? "All the games together, a day" : which == ALL_DAYS ? "Every day (Monday shown)"
                                                                                         : day_name[which]);
    add(UI_VALUE, 0, "Limit", limit_words(limit_now()), 0, 0);
    ui_gap(&list);
    add_steps(limit_now());
    if (message[0])
        ui_note(&list, message, message_bad);
}

static void build_bed(void)
{
    int d = which == ALL_DAYS ? 1 : which;
    ui_caption(&list, which == ALL_DAYS ? "Every night (Monday shown)" : day_name[d]);
    ui_add(&list, (struct ui_row){ .kind = UI_SWITCH, .id = ID_BED_ON, .label = "Bedtime", .on = ctl.bed_on[d] });
    add(UI_VALUE, 0, "From", clock_words(ctl.bed_start[d]), 0, 0);
    add(UI_ACTION, ID_START_UP, "Start later", 0, 0, 0);
    add(UI_ACTION, ID_START_DOWN, "Start earlier", 0, 0, 0);
    ui_gap(&list);
    add(UI_VALUE, 0, "Until", clock_words(ctl.bed_end[d]), 0, 0);
    add(UI_ACTION, ID_END_UP, "End later", 0, 0, 0);
    add(UI_ACTION, ID_END_DOWN, "End earlier", 0, 0, 0);
    if (message[0])
        ui_note(&list, message, message_bad);
}

static void build_apps(void)
{
    for (int i = 0; i < ctl.napps && i < UI_ITEMS - 4; i++)
        add(UI_NAV, ID_ROW + i, ctl.rules[i].name, mode_words(&ctl.rules[i]), 0, 0);
    ui_note(&list, "Clock and Family are always open.", 0);
}

static const struct k86_family_rule *the_app(void)
{
    for (int i = 0; i < ctl.napps; i++)
        if (!strcmp(ctl.rules[i].name, app_name))
            return &ctl.rules[i];
    return 0;
}

static void build_app(void)
{
    const struct k86_family_rule *a = the_app();
    if (!a)
        return;
    char t[24];
    long_time(t, (uint32_t)a->used_s);
    ui_caption(&list, app_name);
    add(UI_VALUE, 0, "Used today", keep(t), 0, 0);
    ui_gap(&list);
    add(UI_CHOICE, ID_ALLOWED, "Allowed", 0, 0, a->mode == K86_FAM_NORMAL);
    add(UI_CHOICE, ID_ALWAYS, "Always open", 0, "Also at bedtime and when time is up", a->mode == K86_FAM_ALWAYS);
    add(UI_CHOICE, ID_BLOCKED, "Blocked", 0, 0, a->mode == K86_FAM_BLOCKED);
    if (a->mode == K86_FAM_NORMAL) {
        ui_caption(&list, "A day, this app");
        add(UI_VALUE, 0, "Limit", limit_words(a->limit_min), 0, 0);
        add_steps(a->limit_min);
    }
    if (message[0])
        ui_note(&list, message, message_bad);
}

/* Linking the parents' own phones (the shell talks to the server; this shows what it says). */
static void build_link(void)
{
    if (ctl.link == K86_LINK_NONE) {
        ui_caption(&list, "No family server is set up in this system.");
        return;
    }
    ui_caption(&list, ctl.nparents ? "Linked now" : "No parent" TEXT_RSQUO "s phone is linked yet.");
    for (int i = 0; i < ctl.nparents && i < K86_FAM_PARENTS; i++)
        add(UI_VALUE, 0, ctl.parent[i][0] ? ctl.parent[i] : "A parent", 0, 0, 0);
    ui_gap(&list);
    if (ctl.code[0]) {
        char t[16], *p = t;
        for (int i = 0; ctl.code[i] && i < 11; i++) {       /* "1234 5678" */
            if (i == 4)
                *p++ = ' ';
            *p++ = ctl.code[i];
        }
        *p = '\0';
        add(UI_VALUE, 0, "Code", keep(t), 0, 0);
        ui_note(&list, "Type it in the parents" TEXT_RSQUO " app. It works once,", 0);
        char left[48], *q = put(left, "for another ");
        long_time(q, (uint32_t)ctl.code_s);
        ui_note(&list, keep(left), 0);
    } else if (ctl.link_busy) {
        ui_note(&list, "Asking the server...", 0);
    } else {
        add(UI_ACTION, ID_CODE, "Show a linking code", 0, 0, 0);
    }
    if (ctl.nparents) {
        ui_gap(&list);
        add(UI_DANGER, ID_UNLINK, "Unlink all parents" TEXT_RSQUO " phones", 0, 0, 0);
    }
    if (ctl.link_error)
        ui_note(&list, "Couldn" TEXT_RSQUO "t reach the server. Check Wi-Fi.", 1);
    if (message[0])
        ui_note(&list, message, message_bad);
}

/* Websites: which of them, adult sites, and the way to the list. */
static void build_web(void)
{
    add(UI_CHOICE, ID_WEB_ALL, "No limits", 0, 0, ctl.web_mode == K86_FAM_WEB_ALL);
    add(UI_CHOICE, ID_WEB_BLOCK, "Block these sites", 0, 0, ctl.web_mode == K86_FAM_WEB_BLOCK);
    add(UI_CHOICE, ID_WEB_ONLY, "Only these sites", 0, 0, ctl.web_mode == K86_FAM_WEB_ONLY);
    if (ctl.web_mode) {
        ui_gap(&list);
        char t[8];
        putn(t, (uint32_t)ctl.nsites[web_list()]);
        add(UI_NAV, ID_SITES, ctl.web_mode == K86_FAM_WEB_ONLY ? "Allowed sites" : "Blocked sites", keep(t), 0, 0);
    }
    if (ctl.web_mode == K86_FAM_WEB_BLOCK) {
        ui_note(&list, "Proxy and translation sites can get round", 0);
        ui_note(&list, "a block list. Only these sites is stricter.", 0);
    } else if (ctl.web_mode == K86_FAM_WEB_ONLY) {
        ui_note(&list, "Class Charts" TEXT_RSQUO " own site is always allowed.", 0);
    }
    ui_gap(&list);
    ui_add(&list, (struct ui_row){ .kind = UI_SWITCH, .id = ID_ADULT, .label = "Block adult sites", .on = ctl.web_dns });
    ui_note(&list, "Uses Cloudflare" TEXT_RSQUO "s family service, which", 0);
    ui_note(&list, "sees the name of every site looked up.", 0);
    closed_note();
    if (message[0])
        ui_note(&list, message, message_bad);
}

static void build_sites(void)
{
    int l = web_list(), n = ctl.nsites[l];
    ui_caption(&list, !n ? "No sites yet." : l == K86_FAM_LIST_ONLY ? "Allowed sites" : "Blocked sites");
    for (int i = 0; i < n; i++)
        add(UI_NAV, ID_ROW + i, ctl.sites[l][i], 0, 0, 0);
    ui_gap(&list);
    if (n < K86_FAM_SITES)
        add(UI_ACTION, ID_ADD, "Add a site", 0, 0, 0);
    ui_note(&list, "A name covers the addresses under it.", 0);
    if (message[0])
        ui_note(&list, message, message_bad);
}

static void build_site(void)
{
    ui_caption(&list, site_name);
    add(UI_DANGER, ID_REMOVE, "Remove from the list", 0, 0, 0);
    if (message[0])
        ui_note(&list, message, message_bad);
}

static void draw_entry(struct gfx_surface *s, struct gfx_rect r, int arg, int lit)
{
    (void)arg, (void)lit;
    entry.r = (struct gfx_rect){ r.x + UI_SIDE, r.y + 24, r.w - 2 * UI_SIDE, ENTRY_H - 48 };
    entry.under = theme_get()->window_bg;
    wg_entry_draw(s, &entry);
}

static void build_add(void)
{
    ui_caption(&list, web_list() == K86_FAM_LIST_ONLY ? "A site to allow" : "A site to block");
    ui_target(&list, ui_block(&list, ENTRY_H), UI_NONE, draw_entry, 0);
    ui_note(&list, "Like example.com. Enter adds it.", 0);
    if (message[0])
        ui_note(&list, message, message_bad);
}

static const char *title_of(enum view v)
{
    static const char *const titles[] = { "Family", "Rules", "Parents", "Parent controls", "Daily limit", "Limit",
                                          "Bedtime", "Bedtime", "Apps", "App", "Phones",
                                          "Websites", "Sites", "Site", "Add a site" };
    return titles[v];
}

static void draw(void)
{
    pooled = 0;
    ui_clear(&list, canvas.w);
    switch (view) {
    case V_MAIN:   build_main(); break;
    case V_RULES:  build_rules(); break;
    case V_PIN:    build_pin(); break;
    case V_PARENT: build_parent(); break;
    case V_DAYS:   build_days(0); break;
    case V_LIMIT:  build_limit(); break;
    case V_BEDS:   build_days(1); break;
    case V_BED:    build_bed(); break;
    case V_APPS:   build_apps(); break;
    case V_APP:    build_app(); break;
    case V_LINK:   build_link(); break;
    case V_WEB:    build_web(); break;
    case V_SITES:  build_sites(); break;
    case V_SITE:   build_site(); break;
    case V_ADD:    build_add(); break;
    }
    ui_draw(&list, &canvas);
    ui_present_page(0);
}

/* --- going about ------------------------------------------------------------------------------ */

static void say(const char *s, int bad)
{
    put(message, s);
    message_bad = bad;
}

static void forget(void)
{
    memset(pin, 0, sizeof(pin));
    memset(typed, 0, sizeof(typed));
    memset(first, 0, sizeof(first));
}

static void go(enum view v)
{
    if (v != view)
        ui_page_turn(v != V_MAIN && v > view);  /* it slides: in deeper, out back up (sdk/ui.h) */
    view = v;
    message[0] = '\0';
    if (v == V_MAIN || v == V_RULES)
        forget();
    ui_bar_set(title_of(v), 1);
    ui_reset(&list);
    k86_back_wanted(v != V_MAIN);
    k86_keyboard_wanted(v == V_ADD);
    k86_logf("family: page %s", title_of(v));
    draw();
}

static int get(void)
{
    struct k86_family_ctl c;
    memset(&c, 0, sizeof(c));
    c.op = K86_FAMCTL_GET;
    if (view == V_LINK && pin[0]) {             /* the code and who is linked need the PIN */
        c.op = K86_FAMCTL_CHECK;
        put(c.pin, pin);
    }
    int err = k86_family_ctl(&c);
    int changed = !have_ctl || memcmp(&c, &ctl, sizeof(c)) != 0;
    have_ctl = !err;
    ctl = c;
    return changed;
}

static int send(int op, int a, int b, int c, int d, const char *new_pin)
{
    struct k86_family_ctl q;
    memset(&q, 0, sizeof(q));
    q.op = op;
    q.a = a, q.b = b, q.c = c, q.d = d;
    put(q.pin, pin);
    if (new_pin)
        put(q.new_pin, new_pin);
    put(q.app, app_name);
    put(q.site, site_name);
    int err = k86_family_ctl(&q);
    ctl = q;
    have_ctl = err != -ENODEV;
    k86_logf("family: change %d: %d", op, err);
    return err;
}

/* The typed site, onto the list. */
static void add_site(void)
{
    if (!entry.len)
        return;
    int n = 0;
    for (; entry.text[n] && n < K86_FAM_SITE_MAX - 1; n++)
        site_name[n] = entry.text[n];
    site_name[n] = '\0';
    if (entry.text[n]) {
        say("That name is too long.", 1);
        draw();
        return;
    }
    int err = send(K86_FAMCTL_WEB_SITE, web_list(), 1, 0, 0, 0);
    if (err == -EPERM || err == -EBUSY) {
        go(V_MAIN);
        return;
    }
    if (!err) {
        go(V_SITES);
        return;
    }
    say(err == -EINVAL ? "That isn" TEXT_RSQUO "t a site" TEXT_RSQUO "s name."
        : err == -ENOSPC ? "The list is full." : "That couldn" TEXT_RSQUO "t be saved.", 1);
    draw();
}

/* A change from the parents' pages. */
static void change(int op, int a, int b, int c, int d)
{
    int err = send(op, a, b, c, d, 0);
    if (err == -EPERM || err == -EBUSY) {       /* the PIN isn't theirs any more */
        go(V_MAIN);
        return;
    }
    say(err ? "That couldn" TEXT_RSQUO "t be saved." : "", err != 0);
    draw();
}

static void ask(enum purpose p)
{
    purpose = p;
    memset(typed, 0, sizeof(typed));
    go(V_PIN);
}

static void parent(void)
{
    get();
    changing = 0;
    forget();
    ask(ctl.has_pin ? P_LOGIN : P_NEW);
}

static void wait_words(void)
{
    char t[64], *p = put(t, "Too many tries. Wait ");
    long_time(p, (uint32_t)ctl.wait_s);
    say(t, 1);
}

static void pin_done(void)
{
    if (strlen(typed) < PIN_MIN)
        return;
    if (purpose == P_LOGIN) {
        put(pin, typed);
        int err = send(K86_FAMCTL_CHECK, 0, 0, 0, 0, 0);
        memset(typed, 0, sizeof(typed));
        if (!err) {
            session = ctl.session;
            go(V_PARENT);
            return;
        }
        memset(pin, 0, sizeof(pin));
        if (ctl.wait_s)
            wait_words();
        else
            say("Wrong PIN.", 1);
    } else if (purpose == P_NEW) {
        put(first, typed);
        memset(typed, 0, sizeof(typed));
        purpose = P_AGAIN;
        message[0] = '\0';
        ui_reset(&list);
    } else if (strcmp(first, typed)) {
        memset(typed, 0, sizeof(typed));
        purpose = P_NEW;
        say("Those two weren" TEXT_RSQUO "t the same.", 1);
    } else {
        int err = send(K86_FAMCTL_SET_PIN, 0, 0, 0, 0, typed);
        if (!err) {
            put(pin, typed);
            memset(typed, 0, sizeof(typed));
            memset(first, 0, sizeof(first));
            session = ctl.session;
            go(V_PARENT);
            return;
        }
        memset(typed, 0, sizeof(typed));
        purpose = P_NEW;
        say("That couldn" TEXT_RSQUO "t be saved.", 1);
    }
    draw();
}

static void key(int k)
{
    int n = (int)strlen(typed);
    if (k == 11) {
        pin_done();
        return;
    }
    message[0] = '\0';
    if (k == 10) {
        if (n)
            typed[n - 1] = '\0';
    } else if (n < PIN_MAX) {
        typed[n] = (char)('0' + k);
        typed[n + 1] = '\0';
    }
    draw();
}

/* A limit moved by a step. From "no limit" it starts at two hours. */
static int stepped(int min, int id)
{
    if (id == ID_NONE_LIMIT)
        return -1;
    if (min < 0)
        return 120;
    min += id == ID_UP ? 15 : id == ID_DOWN ? -15 : id == ID_UPH ? 60 : -60;
    return min < 0 ? 0 : min > 24 * 60 ? 24 * 60 : min;
}

static void chose_bed(int id)
{
    int d = which == ALL_DAYS ? 1 : which, day = which == ALL_DAYS ? -1 : which;
    int on = ctl.bed_on[d], from = ctl.bed_start[d], until = ctl.bed_end[d];
    if (id == ID_BED_ON)
        on = !on;
    else if (id == ID_START_UP)
        from = (from + 30) % 1440;
    else if (id == ID_START_DOWN)
        from = (from + 1410) % 1440;
    else if (id == ID_END_UP)
        until = (until + 30) % 1440;
    else if (id == ID_END_DOWN)
        until = (until + 1410) % 1440;
    else
        return;
    change(K86_FAMCTL_BEDTIME, day, on, from, until);
}

static void chose(int id)
{
    switch (view) {
    case V_MAIN:
        if (id == ID_RULES)
            go(V_RULES);
        else if (id == ID_PARENT)
            parent();
        break;
    case V_PIN:
        if (id >= ID_KEY && id < ID_KEY + 12)
            key(id - ID_KEY);
        break;
    case V_PARENT:
        if (id == ID_ON)
            change(K86_FAMCTL_SET_ON, !ctl.on, 0, 0, 0);
        else if (id == ID_LOCK)
            change(K86_FAMCTL_LOCK_NOW, !ctl.lock_now, 0, 0, 0);
        else if (id >= ID_MORE15 && id <= ID_NOMORE)
            change(K86_FAMCTL_BONUS, id == ID_MORE15 ? 15 : id == ID_MORE30 ? 30 : id == ID_MORE60 ? 60 : 0, 0, 0, 0);
        else if (id == ID_DAYS)
            go(V_DAYS);
        else if (id == ID_BEDS)
            go(V_BEDS);
        else if (id == ID_APPS)
            go(V_APPS);
        else if (id == ID_WEB)
            go(V_WEB);
        else if (id == ID_PHONES) {
            go(V_LINK);
            get();
            draw();
        } else if (id == ID_GAMES) {
            which = GAMES;
            go(V_LIMIT);
        } else if (id == ID_PIN) {
            changing = 1;
            ask(P_NEW);
        }
        break;
    case V_DAYS:
    case V_BEDS:
        if (id >= ID_ROW && id <= ID_ROW + ALL_DAYS) {
            which = id - ID_ROW;
            go(view == V_DAYS ? V_LIMIT : V_BED);
        }
        break;
    case V_LIMIT:
        if (id >= ID_NONE_LIMIT && id <= ID_DOWNH) {
            int v = stepped(limit_now(), id);
            if (which == GAMES)
                change(K86_FAMCTL_GAMES, v, 0, 0, 0);
            else
                change(K86_FAMCTL_DAY_LIMIT, which == ALL_DAYS ? -1 : which, v, 0, 0);
        }
        break;
    case V_BED:
        chose_bed(id);
        break;
    case V_APPS:
        if (id >= ID_ROW && id < ID_ROW + ctl.napps) {
            put(app_name, ctl.rules[id - ID_ROW].name);
            go(V_APP);
        }
        break;
    case V_APP: {
        const struct k86_family_rule *a = the_app();
        if (!a)
            break;
        if (id >= ID_ALLOWED && id <= ID_BLOCKED)
            change(K86_FAMCTL_APP, id == ID_ALLOWED ? K86_FAM_NORMAL : id == ID_ALWAYS ? K86_FAM_ALWAYS : K86_FAM_BLOCKED,
                   id == ID_ALLOWED ? a->limit_min : -1, 0, 0);
        else if (id >= ID_NONE_LIMIT && id <= ID_DOWNH)
            change(K86_FAMCTL_APP, K86_FAM_NORMAL, stepped(a->limit_min, id), 0, 0);
        break;
    }
    case V_WEB:
        if (id >= ID_WEB_ALL && id <= ID_WEB_ONLY)
            change(K86_FAMCTL_WEB_MODE, id - ID_WEB_ALL, 0, 0, 0);
        else if (id == ID_ADULT)
            change(K86_FAMCTL_WEB_DNS, !ctl.web_dns, 0, 0, 0);
        else if (id == ID_SITES)
            go(V_SITES);
        break;
    case V_SITES:
        if (id == ID_ADD) {
            wg_entry_set(&entry, "");
            entry.focused = 1;
            go(V_ADD);
        } else if (id >= ID_ROW && id < ID_ROW + ctl.nsites[web_list()]) {
            memcpy(site_name, ctl.sites[web_list()][id - ID_ROW], K86_FAM_SITE_MAX);
            go(V_SITE);
        }
        break;
    case V_SITE:
        if (id == ID_REMOVE) {
            int err = send(K86_FAMCTL_WEB_SITE, web_list(), 0, 0, 0, 0);
            if (err == -EPERM || err == -EBUSY)
                go(V_MAIN);
            else if (!err)
                go(V_SITES);
            else {
                say("That couldn" TEXT_RSQUO "t be saved.", 1);
                draw();
            }
        }
        break;
    case V_LINK:
        if (id == ID_CODE)
            change(K86_FAMCTL_LINK, 0, 0, 0, 0);
        else if (id == ID_UNLINK)
            change(K86_FAMCTL_UNLINK, 0, 0, 0, 0);
        break;
    default:
        break;
    }
}

/* One page up. 0 on the main one: Family closes. */
static int back(void)
{
    switch (view) {
    case V_MAIN:   return 0;
    case V_RULES:
    case V_PARENT: go(V_MAIN); break;
    case V_PIN:    go(changing && pin[0] ? V_PARENT : V_MAIN); break;
    case V_LIMIT:  go(which == GAMES ? V_PARENT : V_DAYS); break;
    case V_BED:    go(V_BEDS); break;
    case V_APP:    go(V_APPS); break;
    case V_SITES:  go(V_WEB); break;
    case V_SITE:
    case V_ADD:    go(V_SITES); break;
    default:       go(V_PARENT); break;
    }
    return 1;
}

static int in_front(void)
{
    static struct k86_task task[K86_TASKS_MAX];
    struct k86_meminfo mem;
    int n = k86_tasks(task, K86_TASKS_MAX, &mem);
    for (int i = 0; i < n; i++)
        if (task[i].flags & K86_TASK_SELF)
            return (task[i].flags & K86_TASK_FRONT) != 0;
    return 1;
}

/* The parents' pages (the PIN is held) end when the phone is no longer theirs to hold. */
static void guard(void)
{
    if (view == V_MAIN || view == V_RULES || !pin[0])
        return;
    if (ctl.session != session || k86_uptime_ms() - touched_ms >= IDLE_MS || !in_front()) {
        k86_log("family: parent pages closed");
        go(V_MAIN);
    }
}

static int refresh(void)
{
    struct k86_family f;
    int changed = 0;
    if (!k86_family(&f)) {
        changed = memcmp(&f, &fam, sizeof(f)) != 0;
        fam = f;
    }
    changed |= get();
    return changed;
}

/* Opened from the "time's up" screen's Parent button. */
static void asked(void)
{
    struct k86_open_request r;
    if (!k86_take_open(&r) && !strcmp(r.name, "parent")) {
        touched_ms = k86_uptime_ms();
        if (!pin[0])
            parent();
    }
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
    shown_today = fam.today_s;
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
    draw();
    log_state();
    asked();
    k86_timer_set(REFRESH_MS);
    for (;;) {
        struct k86_event ev;
        if (k86_wait_event(&ev))
            return 1;
        switch (ev.type) {
        case K86_EVENT_POINTER: {
            enum ui_tapped tapped;
            touched_ms = k86_uptime_ms();
            if (ui_bar_pointer(&ev, &tapped)) {
                if (tapped == UI_TAPPED_BACK && !back())
                    return 0;
                break;
            }
            ev.y -= UI_BAR_H;
            enum view was = view;
            int id = ui_pointer(&list, &ev);
            if (id != UI_NONE)
                chose(id);
            if (view == was && (list.dirty || ui_gliding(&list)))
                draw();
            k86_timer_set(ui_gliding(&list) ? TICK_MS : REFRESH_MS);
            break;
        }
        case K86_EVENT_SCROLL:
            ev.y -= UI_BAR_H;
            ui_wheel(&list, ev.id);
            if (list.dirty)
                draw();
            break;
        case K86_EVENT_KEY:
            touched_ms = k86_uptime_ms();
            if (ev.key.pressed && ev.key.key == KEY_ESC) {
                if (!back())
                    return 0;
            } else if (view == V_ADD) {
                if (wg_entry_key(&entry, &ev.key) == WG_ENTRY_ACTIVATE)
                    add_site();
                else
                    draw();
            }
            break;
        case K86_EVENT_TIMER:
            if (ui_gliding(&list)) {
                ui_tick(&list, k86_uptime_ms());
                draw();
                if (!ui_gliding(&list))
                    k86_timer_set(REFRESH_MS);
            } else {
                int changed = refresh();
                guard();
                if (changed)
                    draw();
                if (fam.today_s != shown_today)
                    log_state();
            }
            break;
        case K86_EVENT_OPEN:
            asked();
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

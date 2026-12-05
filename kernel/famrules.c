/* LiteKern Go: the family controls' rules (see kernel/famrules.h). */
#include "kernel/famrules.h"
#include "kernel/apps.h"
#include "kernel/desktop.h"
#include "kernel/errno.h"
#include "kernel/family.h"
#include "kernel/famlink.h"
#include "kernel/io.h"
#include "kernel/lockscreen.h"
#include "kernel/machine.h"
#include "kernel/printk.h"
#include "kernel/settings.h"
#include "kernel/sha256.h"
#include "kernel/string.h"
#include "kernel/timing.h"

#define FILE_A "rules.a"
#define FILE_B "rules.b"
#define FILE_MAX 16384
#define NAME_LEN 32
#define RULES APPS_MAX
#define PIN_MIN 6
#define PIN_MAX 12
#define ROUNDS 20000
#define FREE_TRIES 3                /* wrong PINs before the waits begin */
#define WAIT_S 30                   /* the first wait; it doubles ... */
#define WAIT_MAX_S 900              /* ... up to this */
#define BONUS_MAX_S (12 * 3600)
#define MORE_S 120                  /* the "2 more minutes" button */
#define EXTRAS (2 * (RULES + 2))    /* for each app, the screen time and the games: the button's, and
                                     * a parent's answer (the name with a '+' before it) */
#define DAY_KEY ":day"              /* ... the last two under names no app has */
#define GAMES_KEY ":games"
#define WEB_MAX 8192                /* the engine's copy of the website rules */

/* The games the parents can limit together. */
static const char *const games[] = { "Brickfit", "Snake", "Stackfall", "Melon Knife", "Traffic Racer",
                                     "Blocksmith" };

struct rule {
    char name[NAME_LEN];
    int mode;                       /* K86_FAM_NORMAL, _BLOCKED, _ALWAYS */
    int limit_min;                  /* -1: none */
};

struct extra {                      /* 2 more minutes, taken */
    int32_t day;                    /* family_today_key() it was taken on: once a day */
    uint32_t until;                 /* the limit is lifted until this much has been used that day */
    char name[NAME_LEN];
};

static struct rules {
    int on, has_pin;
    uint8_t salt[16], hash[32];
    int fails;
    int zone;                       /* the time zone while the controls are on */
    int day_limit[7];               /* minutes, -1: none */
    int bed_on[7], bed_start[7], bed_end[7];    /* minutes from midnight */
    int games_limit;                /* minutes, -1: none */
    int lock_now;
    uint32_t bonus_s;
    int web_mode, web_dns;          /* K86_FAM_WEB_*; block adult sites */
    int nsites[2];                  /* by K86_FAM_LIST_* */
    char site[2][K86_FAM_SITES][K86_FAM_SITE_MAX];
    int nrules;
    struct rule rule[RULES];
    int nextra;
    struct extra extra[EXTRAS];
} r, backup;

static int loaded;
static uint32_t seq;
static uint32_t wait_from;          /* family_host_ms() when the current wait began */
static uint32_t session = 1;        /* moves on when the phone stops being in use */
static int was_in_use, was_bed, last_phone;
static int32_t bonus_day;
static char text[FILE_MAX];

static void defaults(struct rules *o)
{
    memset(o, 0, sizeof(*o));
    o->zone = -1;
    o->games_limit = -1;
    for (int i = 0; i < 7; i++) {
        o->day_limit[i] = -1;
        o->bed_start[i] = 21 * 60;
        o->bed_end[i] = 7 * 60;
    }
}

static void copy_name(char *dst, const char *src)
{
    int n = 0;
    for (; src[n] && n < NAME_LEN - 1; n++)
        dst[n] = src[n];
    dst[n] = '\0';
}

/* --- the file ------------------------------------------------------------------------------- */

static const char *number(const char *p, int *v)
{
    int neg = *p == '-', n = 0, any = 0;
    p += neg;
    while (*p >= '0' && *p <= '9' && n < 100000000) {
        n = n * 10 + (*p++ - '0');
        any = 1;
    }
    if (!any)
        return 0;
    *v = neg ? -n : n;
    while (*p == ' ')
        p++;
    return p;
}

static int starts(const char *p, const char *w)
{
    for (; *w; p++, w++)
        if (*p != *w)
            return 0;
    return 1;
}

static int unhex(const char *s, uint8_t *out, int n)
{
    for (int i = 0; i < 2 * n; i++) {
        char c = s[i];
        int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (v < 0)
            return -1;
        out[i / 2] = (uint8_t)(i & 1 ? out[i / 2] | v : v << 4);
    }
    return 0;
}

static void hex(char *out, const uint8_t *p, int n)
{
    for (int i = 0; i < n; i++) {
        out[2 * i] = "0123456789abcdef"[p[i] >> 4];
        out[2 * i + 1] = "0123456789abcdef"[p[i] & 15];
    }
    out[2 * n] = '\0';
}

/* --- website names ---------------------------------------------------------------------------- */

/* What was typed, as a site's name: "HTTPS://www.Example.com/page" is "example.com". 0, or -1 if
 * there's no name in it (a bare number address is none). */
static int site_name(const char *typed, char *out)
{
    char t[K86_FAM_SITE_MAX + 32];
    int n = 0;
    while (*typed == ' ')
        typed++;
    for (; *typed && n < (int)sizeof(t) - 1; typed++)
        t[n++] = *typed >= 'A' && *typed <= 'Z' ? (char)(*typed + 32) : *typed;
    if (*typed)
        return -1;
    while (n && t[n - 1] == ' ')
        n--;
    t[n] = '\0';
    char *p = t;
    for (char *q = t; *q; q++)
        if (q[0] == ':' && q[1] == '/' && q[2] == '/') {
            p = q + 3;
            break;
        }
    if (p[0] == 'w' && p[1] == 'w' && p[2] == 'w' && p[3] == '.')
        p += 4;
    int len = 0, dot = -1, letters = 0;
    for (; p[len] && p[len] != '/' && p[len] != '?' && p[len] != '#' && p[len] != ':'; len++) {
        char c = p[len];
        if (c == '.') {
            if (!len || p[len - 1] == '.' || p[len - 1] == '-')
                return -1;
            dot = len;
            letters = 0;
        } else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || (c == '-' && len && p[len - 1] != '.')) {
            letters += c >= 'a' && c <= 'z';
        } else {
            return -1;
        }
    }
    if (len >= K86_FAM_SITE_MAX || dot < 0 || dot == len - 1 || p[len - 1] == '-' || !letters)
        return -1;                  /* the last part has a letter: not 10.0.0.1 */
    memcpy(out, p, (size_t)len);
    out[len] = '\0';
    return 0;
}

static int site_at(const struct rules *o, int list, const char *name)
{
    for (int i = 0; i < o->nsites[list]; i++)
        if (!strcmp(o->site[list][i], name))
            return i;
    return -1;
}

static void site_add(struct rules *o, int list, const char *name)
{
    if (site_at(o, list, name) < 0 && o->nsites[list] < K86_FAM_SITES)
        ksnprintf(o->site[list][o->nsites[list]++], K86_FAM_SITE_MAX, "%s", name);
}

/* 1 if t is a whole rules file. */
static int parse(const char *t, struct rules *o, uint32_t *seq_out)
{
    int whole = 0, v[5];
    uint32_t sq = 0;
    defaults(o);
    if (!starts(t, "family-rules 1\n"))
        return 0;
    for (const char *p = t; *p;) {
        const char *eol = p, *q;
        while (*eol && *eol != '\n')
            eol++;
        if (starts(p, "seq ") && number(p + 4, &v[0]))
            sq = (uint32_t)v[0];
        else if (starts(p, "on ") && number(p + 3, &v[0]))
            o->on = v[0] != 0;
        else if (starts(p, "pin ") && eol - p == 4 + 32 + 1 + 64)
            o->has_pin = !unhex(p + 4, o->salt, 16) && !unhex(p + 4 + 33, o->hash, 32);
        else if (starts(p, "fails ") && number(p + 6, &v[0]))
            o->fails = v[0];
        else if (starts(p, "zone ") && number(p + 5, &v[0]))
            o->zone = v[0];
        else if (starts(p, "games ") && number(p + 6, &v[0]))
            o->games_limit = v[0];
        else if (starts(p, "locknow ") && number(p + 8, &v[0]))
            o->lock_now = v[0] != 0;
        else if (starts(p, "bonus ") && number(p + 6, &v[0]))
            o->bonus_s = v[0] > 0 && v[0] <= BONUS_MAX_S ? (uint32_t)v[0] : 0;
        else if (starts(p, "day ")) {
            q = p + 4;
            int k = 0;
            while (k < 5 && q && q < eol)
                q = number(q, &v[k]), k += q != 0;
            if (k == 5 && v[0] >= 0 && v[0] < 7) {
                o->day_limit[v[0]] = v[1];
                o->bed_on[v[0]] = v[2] != 0;
                o->bed_start[v[0]] = v[3];
                o->bed_end[v[0]] = v[4];
            }
        } else if (starts(p, "app ")) {
            q = number(p + 4, &v[0]);
            if (q && (q = number(q, &v[1])) && q < eol && eol - q < NAME_LEN && o->nrules < RULES) {
                struct rule *a = &o->rule[o->nrules++];
                a->mode = v[0];
                a->limit_min = v[1];
                memcpy(a->name, q, (size_t)(eol - q));
                a->name[eol - q] = '\0';
            }
        } else if (starts(p, "more ")) {
            q = number(p + 5, &v[0]);
            if (q && (q = number(q, &v[1])) && q < eol && eol - q < NAME_LEN && o->nextra < EXTRAS) {
                struct extra *x = &o->extra[o->nextra++];
                x->day = v[0];
                x->until = v[1] > 0 ? (uint32_t)v[1] : 0;
                memcpy(x->name, q, (size_t)(eol - q));
                x->name[eol - q] = '\0';
            }
        } else if (starts(p, "web ")) {
            q = number(p + 4, &v[0]);
            if (q && number(q, &v[1]) && v[0] >= K86_FAM_WEB_ALL && v[0] <= K86_FAM_WEB_ONLY) {
                o->web_mode = v[0];
                o->web_dns = v[1] != 0;
            }
        } else if (starts(p, "site ")) {
            q = number(p + 5, &v[0]);
            if (q && (v[0] == 0 || v[0] == 1) && q < eol && eol - q < K86_FAM_SITE_MAX) {
                char typed[K86_FAM_SITE_MAX], name[K86_FAM_SITE_MAX];
                memcpy(typed, q, (size_t)(eol - q));
                typed[eol - q] = '\0';
                if (!site_name(typed, name))
                    site_add(o, v[0], name);
            }
        } else if (starts(p, "end")) {
            whole = 1;
        }
        p = *eol ? eol + 1 : eol;
    }
    *seq_out = sq;
    return whole;
}

static void load(void)
{
    static const char *const names[2] = { FILE_A, FILE_B };
    static struct rules tmp;
    uint32_t best = 0;
    int found = 0;
    defaults(&r);
    for (int i = 0; i < 2; i++) {
        int n = settings_family_read(names[i], text, FILE_MAX - 1);
        if (n == -ENODEV)
            return;                         /* no data disk (yet): ask again */
        if (n <= 0)
            continue;
        text[n] = '\0';
        uint32_t sq = 0;
        if (!parse(text, &tmp, &sq)) {
            kprintf("family: %s isn't whole, skipped\n", names[i]);
            continue;
        }
        if (!found || sq > best) {
            r = tmp;
            best = sq;
            found = 1;
        }
    }
    seq = found ? best : 0;
    wait_from = family_host_ms();           /* a restart doesn't cut a wait short */
    loaded = 1;
    kprintf("family: rules %s\n", !found ? "none" : r.on ? "on" : "off");
}

#define ADD(...)                                                        \
    do {                                                                \
        ksnprintf(text + n, (uint32_t)(FILE_MAX - n), __VA_ARGS__);     \
        n += (int)strlen(text + n);                                     \
    } while (0)

static int save(void)
{
    int n = 0;
    ADD("family-rules 1\nseq %u\non %d\n", (unsigned)(seq + 1), r.on);
    if (r.has_pin) {
        char s[33], h[65];
        hex(s, r.salt, 16);
        hex(h, r.hash, 32);
        ADD("pin %s %s\n", s, h);
    }
    ADD("fails %d\nzone %d\ngames %d\nlocknow %d\nbonus %u\n", r.fails, r.zone, r.games_limit, r.lock_now,
        (unsigned)r.bonus_s);
    for (int i = 0; i < 7; i++)
        ADD("day %d %d %d %d %d\n", i, r.day_limit[i], r.bed_on[i], r.bed_start[i], r.bed_end[i]);
    for (int i = 0; i < r.nrules; i++)
        ADD("app %d %d %s\n", r.rule[i].mode, r.rule[i].limit_min, r.rule[i].name);
    for (int i = 0; i < r.nextra; i++)
        ADD("more %d %u %s\n", (int)r.extra[i].day, (unsigned)r.extra[i].until, r.extra[i].name);
    ADD("web %d %d\n", r.web_mode, r.web_dns);
    for (int l = 0; l < 2; l++)
        for (int i = 0; i < r.nsites[l]; i++)
            ADD("site %d %s\n", l, r.site[l][i]);
    ADD("end\n");
    int err = settings_family_write((seq + 1) % 2 ? FILE_A : FILE_B, text, (uint32_t)n);
    if (err)
        kprintf("family: saving the rules failed (%d)\n", err);
    else
        seq++;
    return err;
}

/* --- the decisions ---------------------------------------------------------------------------- */

/* The website rules as they apply now, to the browser engine and the resolver. Safe to call often. */
static void publish_web(void)
{
    static char out[WEB_MAX];
    int on = famrules_on(), mode = on ? r.web_mode : K86_FAM_WEB_ALL, dns = on && r.web_dns;
    int n = 0;
#define PUT(...)                                                        \
    do {                                                                \
        ksnprintf(out + n, (uint32_t)(WEB_MAX - n), __VA_ARGS__);       \
        n += (int)strlen(out + n);                                      \
    } while (0)
    PUT("lkx-web-rules 1\nmode %s\nsafe %d\n",
        mode == K86_FAM_WEB_BLOCK ? "block" : mode == K86_FAM_WEB_ONLY ? "only" : "off", mode || dns);
    if (mode == K86_FAM_WEB_BLOCK)
        for (int i = 0; i < r.nsites[K86_FAM_LIST_BLOCK]; i++)
            PUT("block %s\n", r.site[K86_FAM_LIST_BLOCK][i]);
    if (mode == K86_FAM_WEB_ONLY) {
        PUT("allow classcharts.com\n");            /* the school's: to close it, block its app */
        for (int i = 0; i < r.nsites[K86_FAM_LIST_ONLY]; i++)
            PUT("allow %s\n", r.site[K86_FAM_LIST_ONLY][i]);
    }
    PUT("end\n");
#undef PUT
    family_host_web(out);
    family_host_dns(dns);
}

/* An app that shows web pages, while there are website rules nothing can carry out. */
static int unfiltered(const char *name)
{
    return r.web_mode && (!strcmp(name, "Browser") || !strcmp(name, "Class Charts")) && !family_host_filter();
}

static const struct rule *rule_of(const char *name)
{
    for (int i = 0; i < r.nrules; i++)
        if (!strcmp(r.rule[i].name, name))
            return &r.rule[i];
    return 0;
}

static int is_game(const char *name)
{
    for (unsigned i = 0; i < sizeof(games) / sizeof(games[0]); i++)
        if (!strcmp(games[i], name))
            return 1;
    return 0;
}

static int fixed(const char *name)  /* nothing the parents set applies to these */
{
    return !strcmp(name, "Clock") || !strcmp(name, "Family");
}

static uint32_t games_used(void)
{
    uint32_t s = 0;
    for (unsigned i = 0; i < sizeof(games) / sizeof(games[0]); i++) {
        const struct rule *a = rule_of(games[i]);
        if (!a || a->mode != K86_FAM_ALWAYS)
            s += family_today_app(games[i]);
    }
    return s;
}

/* Today's 2 more minutes of one limit, 0 if not taken. */
static const struct extra *taken(const char *key)
{
    for (int i = 0; i < r.nextra; i++)
        if (r.extra[i].day == family_today_key() && !strcmp(r.extra[i].name, key))
            return &r.extra[i];
    return 0;
}

/* The seconds a limit of limit_min allows today, the 2 more minutes counted in. */
static int64_t allowed(int limit_min, const char *key)
{
    int64_t s = (int64_t)limit_min * 60;
    const struct extra *x = taken(key);
    if (x && x->until > s)
        s = x->until;
    char granted[NAME_LEN + 1];
    ksnprintf(granted, sizeof(granted), "+%s", key);
    x = taken(granted);
    return x && x->until > s ? x->until : s;
}

/* The weekday (0 Sunday) and minute of the day. 0 if the date isn't known: the weekday is then of
 * the day the count stays on, if there is one, and the minute is -1. */
static int when(int *weekday, int *minute, int *second)
{
    int64_t now = family_now();
    int32_t key = now ? (int32_t)(now / 86400) : family_today_key();
    *weekday = key ? (int)((key + 4) % 7) : -1;
    *minute = now ? (int)(now % 86400 / 60) : -1;
    if (second)
        *second = now ? (int)(now % 60) : 0;
    return now != 0;
}

/* In bedtime at minute m of weekday d? *ends: the minute it ends. */
static int bed_at(int d, int m, int *ends)
{
    int y = (d + 6) % 7;
    if (r.bed_on[d] && r.bed_start[d] != r.bed_end[d] && m >= r.bed_start[d] &&
        (r.bed_start[d] > r.bed_end[d] || m < r.bed_end[d])) {
        *ends = r.bed_end[d];
        return 1;
    }
    if (r.bed_on[y] && r.bed_start[y] > r.bed_end[y] && m < r.bed_end[y]) {    /* last night's */
        *ends = r.bed_end[y];
        return 1;
    }
    return 0;
}

/* The lock the whole phone would have without any bonus time. */
static int due(void)
{
    int d, m, ends;
    if (!r.on)
        return K86_FAM_FREE;
    if (r.lock_now)
        return K86_FAM_LOCKNOW;
    int known = when(&d, &m, 0);
    if (known && bed_at(d, m, &ends))
        return K86_FAM_BEDTIME;
    if (d >= 0 && r.day_limit[d] >= 0 && family_today_total() >= allowed(r.day_limit[d], DAY_KEY))
        return K86_FAM_DAILY;
    return K86_FAM_FREE;
}

int famrules_on(void)
{
    return loaded && r.on && r.has_pin;
}

int famrules_phone(void)
{
    if (!famrules_on())
        return K86_FAM_FREE;
    int why = due();
    return why != K86_FAM_LOCKNOW && r.bonus_s ? K86_FAM_FREE : why;
}

int famrules_app(const char *name)
{
    if (!famrules_on() || !name || fixed(name))
        return K86_FAM_FREE;
    const struct rule *a = rule_of(name);
    if (a && a->mode == K86_FAM_BLOCKED)
        return K86_FAM_BLOCK;
    if (unfiltered(name))
        return K86_FAM_NOFILTER;
    if (a && a->mode == K86_FAM_ALWAYS)
        return K86_FAM_FREE;
    int why = famrules_phone();
    if (why)
        return why;
    if (a && a->limit_min >= 0 && family_today_app(name) >= allowed(a->limit_min, name))
        return K86_FAM_APPTIME;
    if (r.games_limit >= 0 && is_game(name) && games_used() >= allowed(r.games_limit, GAMES_KEY))
        return K86_FAM_GAMES;
    return K86_FAM_FREE;
}

int famrules_offered(const char *name)
{
    if (fixed(name))
        return 1;
    const struct rule *a = rule_of(name);
    return a && a->mode == K86_FAM_ALWAYS;
}

static void clock_words(char *out, int minute)
{
    int h = minute / 60, m = minute % 60;
    if (lockscreen_settings()->clock24)
        ksnprintf(out, 16, "%d:%d%d", h, m / 10, m % 10);
    else
        ksnprintf(out, 16, "%d:%d%d %s", h % 12 ? h % 12 : 12, m / 10, m % 10, h < 12 ? "AM" : "PM");
}

void famrules_words(int reason, const char *app, char *title, char *why)
{
    int d, m, ends = 0;
    char at[16];
    switch (reason) {
    case K86_FAM_LOCKNOW:
        ksnprintf(title, 64, "Locked");
        ksnprintf(why, 64, "Until a parent unlocks it.");
        break;
    case K86_FAM_BEDTIME:
        ksnprintf(title, 64, "Bedtime");
        if (when(&d, &m, 0) && bed_at(d, m, &ends)) {
            clock_words(at, ends);
            ksnprintf(why, 64, "Ends at %s.", at);
        } else {
            ksnprintf(why, 64, "It ends in the morning.");
        }
        break;
    case K86_FAM_DAILY:
        ksnprintf(title, 64, "Time\x88s up");
        ksnprintf(why, 64, "Today\x88s screen time is used up.");
        break;
    case K86_FAM_BLOCK:
        ksnprintf(title, 64, "%s is blocked", app ? app : "This app");
        ksnprintf(why, 64, "A parent blocked it.");
        break;
    case K86_FAM_APPTIME:
        ksnprintf(title, 64, "Time\x88s up for %s", app ? app : "this app");
        ksnprintf(why, 64, "More time tomorrow.");
        break;
    case K86_FAM_GAMES:
        ksnprintf(title, 64, "Time\x88s up for games");
        ksnprintf(why, 64, "More time tomorrow.");
        break;
    case K86_FAM_NOFILTER:
        ksnprintf(title, 64, "%s is closed", app ? app : "This app");
        ksnprintf(why, 64, "Website rules aren\x88t ready on this phone.");
        break;
    default:
        title[0] = why[0] = '\0';
        break;
    }
}

/* Seconds until the whole phone locks, -1: nothing is set to; 0: locked. */
static int32_t phone_left(void)
{
    if (!famrules_on())
        return -1;
    if (r.lock_now)
        return 0;
    int d, m, s, ends;
    int known = when(&d, &m, &s);
    int64_t left = -1;
    if (d >= 0 && r.day_limit[d] >= 0) {
        int64_t v = allowed(r.day_limit[d], DAY_KEY) - family_today_total();
        left = (v > 0 ? v : 0) + r.bonus_s;
    }
    if (known) {
        int64_t bed = -1;
        if (bed_at(d, m, &ends))
            bed = 0;
        else if (r.bed_on[d] && r.bed_start[d] != r.bed_end[d] && m < r.bed_start[d])
            bed = (int64_t)(r.bed_start[d] - m) * 60 - s;
        else if (r.bed_on[(d + 1) % 7] && r.bed_start[(d + 1) % 7] != r.bed_end[(d + 1) % 7])
            bed = (int64_t)(1440 - m + r.bed_start[(d + 1) % 7]) * 60 - s;
        if (bed >= 0) {
            bed += r.bonus_s;
            if (left < 0 || bed < left)
                left = bed;
        }
    }
    return left > 0x7fffffff ? 0x7fffffff : (int32_t)left;
}

/* Seconds this app has left of its own limit or the games', -1: none. */
static int32_t app_left(const char *name, int *games_one)
{
    *games_one = 0;
    if (!famrules_on() || !name || fixed(name))
        return -1;
    const struct rule *a = rule_of(name);
    if (a && a->mode != K86_FAM_NORMAL)
        return -1;
    int64_t left = -1;
    if (a && a->limit_min >= 0)
        left = allowed(a->limit_min, name) - family_today_app(name);
    if (r.games_limit >= 0 && is_game(name)) {
        int64_t v = allowed(r.games_limit, GAMES_KEY) - games_used();
        if (left < 0 || v < left)
            left = v, *games_one = 1;
    }
    return a || r.games_limit >= 0 ? (int32_t)(left < -1 ? 0 : left) : -1;
}

/* --- 2 more minutes --------------------------------------------------------------------------- */

static const char *more_key(int reason, const char *app)
{
    return reason == K86_FAM_DAILY ? DAY_KEY : reason == K86_FAM_GAMES ? GAMES_KEY
           : reason == K86_FAM_APPTIME ? app : 0;
}

static uint32_t used_for(int reason, const char *app)
{
    return reason == K86_FAM_DAILY ? family_today_total()
           : reason == K86_FAM_GAMES ? games_used() : family_today_app(app);
}

/* Today, key's limit is lifted until `until` seconds of it have been used. Saved. */
static int lift(const char *key, uint32_t until)
{
    int32_t today = family_today_key();
    backup = r;
    int n = 0, at = -1;
    for (int i = 0; i < r.nextra; i++)      /* the days before are done with */
        if (r.extra[i].day == today) {
            if (!strcmp(r.extra[i].name, key))
                at = n;
            r.extra[n++] = r.extra[i];
        }
    r.nextra = n;
    if (at < 0) {
        if (n == EXTRAS)
            return -EINVAL;
        at = r.nextra++;
    }
    r.extra[at].day = today;
    r.extra[at].until = until;
    copy_name(r.extra[at].name, key);
    int err = save();
    if (err)
        r = backup;                         /* what isn't saved isn't so */
    return err;
}

int famrules_more(int reason, const char *app)
{
    const char *key = more_key(reason, app);
    return famrules_on() && key && !taken(key);
}

int famrules_take_more(int reason, const char *app)
{
    if (!famrules_more(reason, app))
        return -EPERM;
    const char *key = more_key(reason, app);
    int err = lift(key, used_for(reason, app) + MORE_S);
    if (err)
        return err;
    kprintf("family: 2 more minutes (%s)\n",
            reason == K86_FAM_DAILY ? "screen time" : reason == K86_FAM_GAMES ? "games" : app);
    return 0;
}

/* --- the warnings ----------------------------------------------------------------------------- */

static const int32_t marks[] = { 60, 300, 900 };

/* The mark crossed on the way from `before` down to `now`, the nearest one; 0: none. */
static int crossed(int32_t before, int32_t now)
{
    if (now <= 0)
        return 0;
    for (int i = 0; i < 3; i++)
        if (now <= marks[i] && (before < 0 || before > marks[i]))
            return marks[i];
    return 0;
}

static void warn(int32_t left, const char *of)
{
    char line[64];
    int min = (left + 59) / 60;
    if (of)
        ksnprintf(line, sizeof(line), "%d minute%s left for %s", min, min == 1 ? "" : "s", of);
    else
        ksnprintf(line, sizeof(line), "%d minute%s of screen time left", min, min == 1 ? "" : "s");
    kprintf("family: warning: %s\n", line);
    desktop_family_warn(line);
}

static void warnings(const char *front)
{
    static int32_t phone_before = -1, app_before = -1;
    static char app_name[NAME_LEN];
    int32_t p = phone_left();
    const struct rule *a = front ? rule_of(front) : 0;
    if (a && a->mode == K86_FAM_ALWAYS)
        p = -1;                             /* it won't be closed */
    if (front && fixed(front))
        p = -1;
    if (p >= 0) {
        if (crossed(phone_before, p))
            warn(p, 0);
        phone_before = p;
    } else if (!front || !famrules_offered(front)) {
        phone_before = -1;
    }
    int games_one;
    int32_t q = app_left(front, &games_one);
    if (!front || strcmp(app_name, front)) {
        app_before = -1;
        copy_name(app_name, front ? front : "");
    }
    if (q >= 0 && (p < 0 || q < p)) {
        if (crossed(app_before, q))
            warn(q, games_one ? "games" : front);
        app_before = q;
    }
}

/* --- every second ----------------------------------------------------------------------------- */

void famrules_second(uint32_t secs, int in_use, const char *front)
{
    if (!loaded) {
        load();
        if (!loaded)
            return;
    }
    if (family_host_reset()) {          /* the owner's way out: a forgotten PIN, or a fault */
        defaults(&r);
        save();
        session++;
        kprintf("family: the controls were reset from outside\n");
    }
    publish_web();
    if (was_in_use && !in_use)
        session++;
    was_in_use = in_use;
    if (!famrules_on())
        return;
    if (r.zone >= 0 && machine_timezone() != r.zone) {
        kprintf("family: the time zone was changed while the controls are on: put back\n");
        machine_set_timezone(r.zone);
    }
    int d, m, ends = 0, changed = 0;
    int bed = when(&d, &m, 0) && bed_at(d, m, &ends);
    int32_t today = family_today_key();
    if (!bonus_day)
        bonus_day = today;
    /* Bonus time is today's: it ends with the day, or with the bedtime it was given in. */
    if (r.bonus_s && ((was_bed && !bed) || (today != bonus_day && !bed))) {
        r.bonus_s = 0;
        changed = 1;
        kprintf("family: bonus time ended\n");
    }
    if (!bed)
        bonus_day = today;
    was_bed = bed;
    if (r.bonus_s && in_use && due() && due() != K86_FAM_LOCKNOW && !(front && famrules_offered(front))) {
        r.bonus_s -= secs < r.bonus_s ? secs : r.bonus_s;
        static uint32_t unsaved;
        unsaved += secs;
        if (!r.bonus_s || unsaved >= 60)
            changed = 1, unsaved = 0;
    }
    if (changed)
        save();
    if (in_use)
        warnings(front);
    int phone = famrules_phone();
    if (phone != last_phone) {
        last_phone = phone;
        kprintf("family: %s\n", phone == K86_FAM_LOCKNOW ? "locked (lock now)" : phone == K86_FAM_BEDTIME
                                    ? "locked (bedtime)" : phone == K86_FAM_DAILY ? "locked (daily limit)" : "unlocked");
    }
}

/* --- the PIN ---------------------------------------------------------------------------------- */

static void hash_pin(const uint8_t salt[16], const char *pin, uint8_t out[32])
{
    size_t n = strlen(pin);
    struct sha256 c;
    sha256_init(&c);
    sha256_add(&c, salt, 16);
    sha256_add(&c, pin, n);
    sha256_done(&c, out);
    for (int i = 1; i < ROUNDS; i++) {
        sha256_init(&c);
        sha256_add(&c, out, 32);
        sha256_add(&c, salt, 16);
        sha256_add(&c, pin, n);
        sha256_done(&c, out);
    }
}

static int pin_ok(const char *pin)
{
    int n = 0;
    for (; pin[n]; n++)
        if (pin[n] < '0' || pin[n] > '9')
            return 0;
    return n >= PIN_MIN && n <= PIN_MAX;
}

static void set_pin(const char *pin)
{
    static uint32_t count;
    struct { uint64_t tsc; uint32_t up, n; } seed = { rdtsc(), uptime_ms(), ++count };
    uint8_t h[32];
    sha256(&seed, sizeof(seed), h);
    memcpy(r.salt, h, 16);
    hash_pin(r.salt, pin, r.hash);
    r.has_pin = 1;
}

static uint32_t wait_left(void)
{
    if (r.fails < FREE_TRIES)
        return 0;
    uint32_t w = WAIT_S;
    for (int i = FREE_TRIES; i < r.fails && w < WAIT_MAX_S; i++)
        w *= 2;
    if (w > WAIT_MAX_S)
        w = WAIT_MAX_S;
    uint32_t gone = (family_host_ms() - wait_from) / 1000;
    return gone < w ? w - gone : 0;
}

/* 0 if pin is the parents'. A wrong one is counted, and saved, before the answer. */
static int check(const char *pin)
{
    if (!r.has_pin)
        return -EPERM;
    if (wait_left())
        return -EBUSY;
    uint8_t h[32], d = 0;
    hash_pin(r.salt, pin, h);
    for (int i = 0; i < 32; i++)
        d |= h[i] ^ r.hash[i];
    if (d) {
        if (r.fails < 1000)
            r.fails++;
        wait_from = family_host_ms();
        save();
        kprintf("family: wrong parent PIN (%d in a row)\n", r.fails);
        return -EPERM;
    }
    if (r.fails) {
        r.fails = 0;
        save();
    }
    return 0;
}

/* --- the parents' phones ---------------------------------------------------------------------- */

static int change(const struct k86_family_ctl *c);
static void fill(struct k86_family_ctl *c);

int famrules_ready(void)
{
    return loaded;
}

int famrules_remote(const struct k86_family_ctl *c)
{
    if (!loaded)
        return -ENODEV;
    if (c->op != FAM_OP_RESET && (c->op < K86_FAMCTL_SET_ON || c->op > K86_FAMCTL_BONUS))
        return -EINVAL;
    backup = r;
    int err = 0;
    if (c->op == FAM_OP_RESET)
        defaults(&r);
    else
        err = change(c);
    if (!err)
        err = save();
    if (err)
        r = backup;
    else if (c->op == FAM_OP_RESET)
        session++;
    publish_web();
    return err;
}

int famrules_grant(int reason, const char *app, int minutes)
{
    if (!famrules_on() || minutes <= 0 || minutes > 120)
        return -EINVAL;
    if (reason == K86_FAM_DAILY || reason == K86_FAM_BEDTIME) {
        struct k86_family_ctl c;
        memset(&c, 0, sizeof(c));
        c.op = K86_FAMCTL_BONUS;
        c.a = minutes;
        return famrules_remote(&c);
    }
    if (reason != K86_FAM_APPTIME && reason != K86_FAM_GAMES)
        return -EINVAL;
    if (reason == K86_FAM_APPTIME && (!app || !app[0] || strlen(app) >= NAME_LEN - 1))
        return -EINVAL;
    const char *key = reason == K86_FAM_GAMES ? GAMES_KEY : app;
    char granted[NAME_LEN + 1];
    ksnprintf(granted, sizeof(granted), "+%s", key);
    return lift(granted, used_for(reason, app) + (uint32_t)minutes * 60);
}

/* --- SYS_FAMILY_CTL --------------------------------------------------------------------------- */

static void fill(struct k86_family_ctl *c)
{
    int d, m;
    c->has_pin = r.has_pin;
    c->on = famrules_on();
    c->wait_s = (int32_t)wait_left();
    c->locked = famrules_phone();
    c->left_s = phone_left();
    c->date_known = when(&d, &m, 0);
    c->weekday = d;
    c->minute = m;
    for (int i = 0; i < 7; i++) {
        c->day_limit[i] = r.day_limit[i];
        c->bed_on[i] = r.bed_on[i];
        c->bed_start[i] = r.bed_start[i];
        c->bed_end[i] = r.bed_end[i];
    }
    c->games_limit = r.games_limit;
    c->games_used_s = (int32_t)games_used();
    c->lock_now = r.lock_now;
    c->bonus_s = (int32_t)r.bonus_s;
    c->session = session;
    c->web_mode = r.web_mode;
    c->web_dns = r.web_dns;
    c->web_filter = family_host_filter();
    memset(c->sites, 0, sizeof(c->sites));
    for (int l = 0; l < 2; l++) {
        c->nsites[l] = r.nsites[l];
        memcpy(c->sites[l], r.site[l], (size_t)r.nsites[l] * K86_FAM_SITE_MAX);
    }
    c->napps = 0;
    for (int i = 0; i < builtin_app_count && c->napps < K86_FAMILY_APPS; i++) {
        const char *name = builtin_apps[i].name;
        if (fixed(name))
            continue;
        struct k86_family_rule *o = &c->rules[c->napps++];
        const struct rule *a = rule_of(name);
        memset(o, 0, sizeof(*o));
        copy_name(o->name, name);
        o->mode = a ? a->mode : K86_FAM_NORMAL;
        o->limit_min = a ? a->limit_min : -1;
        o->game = is_game(name);
        o->used_s = (int32_t)family_today_app(name);
        o->reason = famrules_app(name);
    }
}

void famrules_snapshot(struct k86_family_ctl *c)
{
    memset(c, 0, sizeof(*c));
    fill(c);
}

static int minutes_ok(int v)
{
    return v >= -1 && v <= 24 * 60;
}

static int change_site(const struct k86_family_ctl *c, char *kept)
{
    int list = c->a;
    char name[K86_FAM_SITE_MAX];
    if (list != K86_FAM_LIST_BLOCK && list != K86_FAM_LIST_ONLY)
        return -EINVAL;
    if (site_name(c->site, name))
        return -EINVAL;
    int at = site_at(&r, list, name);
    if (c->b) {
        if (at < 0 && r.nsites[list] == K86_FAM_SITES)
            return -ENOSPC;
        site_add(&r, list, name);
    } else if (at >= 0) {
        for (int i = at; i + 1 < r.nsites[list]; i++)
            memcpy(r.site[list][i], r.site[list][i + 1], K86_FAM_SITE_MAX);
        r.nsites[list]--;
    }
    if (kept)
        ksnprintf(kept, K86_FAM_SITE_MAX, "%s", name);
    return 0;
}

static int change(const struct k86_family_ctl *c)
{
    int day = c->a;
    if (c->op == K86_FAMCTL_SET_ON) {
        r.on = c->a != 0;
        if (r.on)
            r.zone = machine_timezone();
        r.lock_now = 0;
        r.bonus_s = 0;
    } else if (c->op == K86_FAMCTL_DAY_LIMIT) {
        if (day < -1 || day > 6 || !minutes_ok(c->b))
            return -EINVAL;
        for (int i = 0; i < 7; i++)
            if (day < 0 || i == day)
                r.day_limit[i] = c->b;
    } else if (c->op == K86_FAMCTL_BEDTIME) {
        if (day < -1 || day > 6 || c->c < 0 || c->c >= 1440 || c->d < 0 || c->d >= 1440)
            return -EINVAL;
        for (int i = 0; i < 7; i++)
            if (day < 0 || i == day) {
                r.bed_on[i] = c->b != 0;
                r.bed_start[i] = c->c;
                r.bed_end[i] = c->d;
            }
    } else if (c->op == K86_FAMCTL_GAMES) {
        if (!minutes_ok(c->a))
            return -EINVAL;
        r.games_limit = c->a;
    } else if (c->op == K86_FAMCTL_APP) {
        char name[NAME_LEN];
        copy_name(name, c->app);
        int known = 0;
        for (int i = 0; i < builtin_app_count; i++)
            known |= !strcmp(builtin_apps[i].name, name);
        if (!known || fixed(name) || c->a < K86_FAM_NORMAL || c->a > K86_FAM_ALWAYS || !minutes_ok(c->b))
            return -EINVAL;
        int i = 0;
        while (i < r.nrules && strcmp(r.rule[i].name, name))
            i++;
        if (c->a == K86_FAM_NORMAL && c->b < 0) {       /* nothing to say about it */
            if (i < r.nrules)
                r.rule[i] = r.rule[--r.nrules];
            return 0;
        }
        if (i == r.nrules) {
            if (r.nrules == RULES)
                return -EINVAL;
            copy_name(r.rule[r.nrules++].name, name);
        }
        r.rule[i].mode = c->a;
        r.rule[i].limit_min = c->a == K86_FAM_NORMAL ? c->b : -1;
    } else if (c->op == K86_FAMCTL_LOCK_NOW) {
        r.lock_now = c->a != 0;
        if (r.lock_now)
            r.bonus_s = 0;
    } else if (c->op == K86_FAMCTL_BONUS) {
        if (c->a < 0 || c->a > BONUS_MAX_S / 60)
            return -EINVAL;
        uint32_t s = c->a ? r.bonus_s + (uint32_t)c->a * 60 : 0;
        r.bonus_s = s > BONUS_MAX_S ? BONUS_MAX_S : s;
        if (c->a)
            r.lock_now = 0;
        bonus_day = family_today_key();
    } else if (c->op == K86_FAMCTL_WEB_MODE) {
        if (c->a < K86_FAM_WEB_ALL || c->a > K86_FAM_WEB_ONLY)
            return -EINVAL;
        r.web_mode = c->a;
    } else if (c->op == K86_FAMCTL_WEB_DNS) {
        r.web_dns = c->a != 0;
    } else if (c->op == K86_FAMCTL_WEB_SITE) {
        return change_site(c, 0);
    } else {
        return -EINVAL;
    }
    return 0;
}

int famrules_ctl(struct k86_family_ctl *c)
{
    int err = 0;
    c->pin[sizeof(c->pin) - 1] = c->new_pin[sizeof(c->new_pin) - 1] = '\0';
    c->app[sizeof(c->app) - 1] = '\0';
    c->site[sizeof(c->site) - 1] = '\0';
    if (!loaded) {
        load();
        if (!loaded) {
            memset(c, 0, sizeof(*c));
            return -ENODEV;
        }
    }
    if (c->op == K86_FAMCTL_GET) {
        ;
    } else if (c->op == K86_FAMCTL_SET_PIN && !r.has_pin) {    /* the first PIN switches the controls on */
        if (!pin_ok(c->new_pin))
            err = -EINVAL;
        else {
            backup = r;
            set_pin(c->new_pin);
            r.on = 1;
            r.fails = 0;
            r.zone = machine_timezone();
            if ((err = save()) != 0)
                r = backup;
            else
                kprintf("family: parent PIN set, controls on\n");
        }
    } else if (!(err = check(c->pin))) {
        backup = r;
        if (c->op == K86_FAMCTL_LINK || c->op == K86_FAMCTL_UNLINK) {
            err = c->op == K86_FAMCTL_LINK ? famlink_code() : famlink_unlink();
        } else if (c->op == K86_FAMCTL_SET_PIN) {
            if (pin_ok(c->new_pin))
                set_pin(c->new_pin);
            else
                err = -EINVAL;
        } else if (c->op != K86_FAMCTL_CHECK) {
            err = c->op == K86_FAMCTL_WEB_SITE ? change_site(c, c->site) : change(c);
        }
        if (!err && c->op != K86_FAMCTL_CHECK && c->op != K86_FAMCTL_LINK && c->op != K86_FAMCTL_UNLINK) {
            if ((err = save()) != 0)
                r = backup;                 /* what isn't saved isn't so */
            else
                kprintf("family: rules changed (%d: %d %d %d %d %s)\n", c->op, c->a, c->b, c->c, c->d,
                        c->op == K86_FAMCTL_WEB_SITE ? c->site : c->app);
        }
    }
    publish_web();
    int authed = !err && c->op != K86_FAMCTL_GET;
    memset(c->pin, 0, sizeof(c->pin));
    memset(c->new_pin, 0, sizeof(c->new_pin));
    memset(c->code, 0, sizeof(c->code));    /* nothing of the caller's goes back as the shell's */
    memset(c->parent, 0, sizeof(c->parent));
    c->code_s = 0;
    fill(c);
    famlink_fill(c, authed);
    return err;
}

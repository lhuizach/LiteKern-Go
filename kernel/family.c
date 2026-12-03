/* LiteKern Go: the screen time count (see kernel/family.h). */
#include "kernel/family.h"
#include "kernel/apps.h"
#include "kernel/desktop.h"
#include "kernel/errno.h"
#include "kernel/famrules.h"
#include "kernel/lockscreen.h"
#include "kernel/machine.h"
#include "kernel/printk.h"
#include "kernel/settings.h"
#include "kernel/setup.h"
#include "kernel/string.h"
#include "kernel/timing.h"
#include "kernel/wm.h"

#define DAYS K86_FAMILY_DAYS
#define APPS K86_FAMILY_APPS
#define NAME_LEN 32
#define SAVE_MS 60000           /* at the latest this long between saves, while there is something new */
#define MAX_STEP_S 10           /* a pause longer than this (the shell stalled) isn't counted */
/* An earlier date than 2026-01-01 is a clock nobody has set: the phone's reads January 1970 after every
 * start until it has been online (its RTC can't be written, docs/FAMILY-PLAN.md). Such a date is no date
 * to count under: the count stays on the newest day on record, or, with none, on a provisional day that
 * the real date then takes over. */
#define PLAUSIBLE_KEY 20454
#define PROVISIONAL_KEY 100
#define FILE_MAX 16384
#define FILE_A "usage.a"
#define FILE_B "usage.b"

struct fapp {
    char name[NAME_LEN];
    uint32_t s;
};
struct fday {
    int32_t key;                /* days since 1970-01-01, 0: not set */
    uint32_t total;
    int n;
    struct fapp app[APPS];
};

static struct fday day[DAYS];   /* consecutive: day[DAYS - 1] is today */
static int loaded;              /* the files were read (or there are none) */
static uint32_t real_prev;      /* the real uptime at the last pass: a long gap is a stall */
static uint32_t last_ms;        /* the clock at the last whole second counted */
static uint32_t saved_ms;       /* ... and at the last save */
static int dirty;
static uint32_t seq;            /* of the last save: the newer of the two files has the higher one */
static int counting_now;
static int warned_back;
static char text[FILE_MAX];
/* The date after a restart (docs/FAMILY-PLAN.md, "The phone's clock"): the phone's clock counts on
 * while it is off but holds no date. While the date is known, the difference between it and the
 * counter is saved with the counts; later the date is the counter plus that. A counter lower than
 * the one saved has started again (the battery was out): then nothing is made of it. */
#define PLAUSIBLE_S ((int64_t)PLAUSIBLE_KEY * 86400)
#define SLACK_S 5
struct anchor {
    int set;
    uint64_t offset, counter;   /* local seconds since 1970 = counter + offset; the counter when saved */
};
static struct anchor anchor;
static int anchor_new;          /* worth saving at once */

/* --- dates --- */

int32_t family_days(int y, int m, int d)
{
    y -= m <= 2;
    int era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (unsigned)((153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1);
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int32_t)doe - 719468;
}

static int weekday_of(int32_t key)
{
    int w = (key + 4) % 7;      /* 1970-01-01 was a Thursday */
    return w < 0 ? w + 7 : w;
}

static int64_t wall_seconds(void)
{
    struct rtc_time t;
    if (family_host_wall(&t))
        return 0;
    int64_t s = (int64_t)family_days(t.year, t.month, t.day) * 86400 + t.hour * 3600 + t.minute * 60 + t.second;
    return s > 0 ? s : 0;
}

int64_t family_now(void)
{
    int64_t wall = wall_seconds();
    uint64_t counter = 0;
    int counted = !family_host_counter(&counter);
    if (wall >= PLAUSIBLE_S) {
        if (counted && (uint64_t)wall > counter) {
            uint64_t off = (uint64_t)wall - counter;
            if (!anchor.set || off > anchor.offset + SLACK_S || off + SLACK_S < anchor.offset) {
                anchor.offset = off;
                anchor.set = 1;
                anchor_new = 1;
            }
            anchor.counter = counter;
        }
        return wall;
    }
    if (!anchor.set || !counted)
        return 0;
    if (counter + SLACK_S < anchor.counter) {
        kprintf("family: the clock's counter started again: the saved date isn't trusted\n");
        anchor.set = 0;
        anchor_new = 1;
        return 0;
    }
    anchor.counter = counter;
    int64_t s = (int64_t)(counter + anchor.offset);
    return s >= PLAUSIBLE_S ? s : 0;
}

/* --- the days --- */

static void clear_day(struct fday *d, int32_t key)
{
    memset(d, 0, sizeof(*d));
    d->key = key;
}

/* A new day: `key` is later than today. The window moves along; days nobody used are empty. */
static void advance(int32_t key)
{
    int32_t gap = key - day[DAYS - 1].key;
    if (gap >= DAYS) {
        for (int i = 0; i < DAYS; i++)
            clear_day(&day[i], key - (DAYS - 1 - i));
    } else {
        memmove(&day[0], &day[gap], (size_t)(DAYS - gap) * sizeof(day[0]));
        for (int i = DAYS - (int)gap; i < DAYS; i++)
            clear_day(&day[i], key - (DAYS - 1 - i));
    }
}

static void set_window(int32_t latest)
{
    for (int i = 0; i < DAYS; i++)
        clear_day(&day[i], latest - (DAYS - 1 - i));
}

/* --- the files --- */

static const char *number(const char *p, uint32_t *v)
{
    uint32_t n = 0;
    int any = 0;
    while (*p >= '0' && *p <= '9' && n < 400000000u) {
        n = n * 10 + (uint32_t)(*p++ - '0');
        any = 1;
    }
    if (!any)
        return 0;
    *v = n;
    return p;
}

static const char *number64(const char *p, uint64_t *v)
{
    uint64_t n = 0;
    int any = 0;
    while (*p >= '0' && *p <= '9' && n < 100000000000ull) {
        n = n * 10 + (uint64_t)(*p++ - '0');
        any = 1;
    }
    if (!any)
        return 0;
    *v = n;
    return p;
}

static void put64(char *out, uint64_t v)
{
    char t[24];
    int n = 0;
    do
        t[n++] = (char)('0' + (int)(v % 10));
    while (v /= 10);
    while (n)
        *out++ = t[--n];
    *out = '\0';
}

static int starts(const char *p, const char *w)
{
    for (; *w; p++, w++)
        if (*p != *w)
            return 0;
    return 1;
}

/* One file's text into out[] (the days, the window set from the newest day in it). 1 if it is whole. */
static int parse(const char *t, struct fday out[DAYS], uint32_t *seq_out, struct anchor *an)
{
    memset(an, 0, sizeof(*an));
    uint32_t latest = 0, sq = 0;
    int whole = 0;
    if (!starts(t, "family-usage 1\n"))
        return 0;
    for (int pass = 0; pass < 2; pass++) {
        for (const char *p = t; *p;) {
            const char *eol = p;
            while (*eol && *eol != '\n')
                eol++;
            uint32_t a = 0, b = 0;
            if (starts(p, "clock ")) {
                const char *q = number64(p + 6, &an->offset);
                an->set = q && *q == ' ' && number64(q + 1, &an->counter);
            } else if (starts(p, "seq ")) {
                if (number(p + 4, &a))
                    sq = a;
            } else if (starts(p, "day ")) {
                const char *q = number(p + 4, &a);
                if (q && *q == ' ' && number(q + 1, &b)) {
                    if (pass == 0 && a > latest)
                        latest = a;
                    if (pass == 1 && a + DAYS > latest && a <= latest)
                        out[DAYS - 1 - (latest - a)].total = b;
                }
            } else if (starts(p, "app ")) {
                const char *q = number(p + 4, &a);
                if (q && *q == ' ' && (q = number(q + 1, &b)) && *q == ' ' && pass == 1 && a + DAYS > latest &&
                    a <= latest) {
                    struct fday *d = &out[DAYS - 1 - (latest - a)];
                    int len = (int)(eol - (q + 1));
                    if (len > 0 && len < NAME_LEN && d->n < APPS) {
                        memcpy(d->app[d->n].name, q + 1, (size_t)len);
                        d->app[d->n].name[len] = '\0';
                        d->app[d->n].s = b;
                        d->n++;
                    }
                }
            } else if (starts(p, "end") && pass == 1) {
                whole = 1;
            }
            p = *eol ? eol + 1 : eol;
        }
        if (pass == 0) {
            if (!latest)
                return 0;
            for (int i = 0; i < DAYS; i++)
                clear_day(&out[i], (int32_t)latest - (DAYS - 1 - i));
        }
    }
    *seq_out = sq;
    return whole;
}

static struct fday cand[DAYS], tmp[DAYS];

/* Read the newer whole file of the two. */
static void load(void)
{
    static const char *const names[2] = { FILE_A, FILE_B };
    uint32_t best = 0;
    int found = 0;
    for (int i = 0; i < 2; i++) {
        int n = settings_family_read(names[i], text, FILE_MAX - 1);
        if (n == -ENODEV)
            return;                         /* no data disk (yet): ask again */
        if (n <= 0)
            continue;
        text[n] = '\0';
        uint32_t sq = 0;
        struct anchor an;
        if (!parse(text, tmp, &sq, &an)) {
            kprintf("family: %s isn't whole, skipped\n", names[i]);
            continue;
        }
        if (!found || sq > best) {
            memcpy(cand, tmp, sizeof(cand));
            best = sq;
            found = 1;
            anchor = an;
        }
    }
    if (found) {
        memcpy(day, cand, sizeof(day));
        seq = best;
        kprintf("family: loaded, day %d so far %u s\n", (int)day[DAYS - 1].key, day[DAYS - 1].total);
    } else {
        kprintf("family: no earlier count\n");
    }
    loaded = 1;
}

static void save(void)
{
    ksnprintf(text, FILE_MAX, "family-usage 1\nseq %u\n", (unsigned)(seq + 1));
    int n = (int)strlen(text);
    if (anchor.set) {
        char off[24], cnt[24];
        put64(off, anchor.offset);
        put64(cnt, anchor.counter);
        ksnprintf(text + n, (uint32_t)(FILE_MAX - n), "clock %s %s\n", off, cnt);
        n = (int)strlen(text);
    }
    for (int i = 0; i < DAYS; i++) {
        if (!day[i].key)
            continue;
        ksnprintf(text + n, (uint32_t)(FILE_MAX - n), "day %d %u\n", (int)day[i].key, day[i].total);
        n = (int)strlen(text);
        for (int a = 0; a < day[i].n && n < FILE_MAX - 80; a++) {
            ksnprintf(text + n, (uint32_t)(FILE_MAX - n), "app %d %u %s\n", (int)day[i].key, day[i].app[a].s,
                      day[i].app[a].name);
            n = (int)strlen(text);
        }
    }
    ksnprintf(text + n, (uint32_t)(FILE_MAX - n), "end\n");
    n = (int)strlen(text);
    int err = settings_family_write((seq + 1) % 2 ? FILE_A : FILE_B, text, (uint32_t)n);
    saved_ms = family_host_ms();
    if (err) {
        kprintf("family: saving failed (%d)\n", err);
        return;
    }
    seq++;
    dirty = 0;
    anchor_new = 0;
    kprintf("family: saved day %d: %u s", (int)day[DAYS - 1].key, day[DAYS - 1].total);
    for (int a = 0; a < day[DAYS - 1].n; a++)
        kprintf(" [%s %u]", day[DAYS - 1].app[a].name, day[DAYS - 1].app[a].s);
    kprintf("\n");
}

/* --- counting --- */

static const char *front_app(void)
{
    struct wm_window *w = wm_top_visible();
    const struct app *a = w ? (const struct app *)wm_owner(w) : 0;
    return a && a->name ? a->name : 0;
}

static void add(uint32_t secs, const char *app)
{
    struct fday *d = &day[DAYS - 1];
    d->total += secs;
    if (app) {
        int i = 0;
        for (; i < d->n; i++)
            if (!strcmp(d->app[i].name, app))
                break;
        if (i == d->n && d->n < APPS) {
            size_t len = strlen(app);
            if (len >= NAME_LEN)
                len = NAME_LEN - 1;
            memcpy(d->app[i].name, app, len);
            d->app[i].name[len] = '\0';
            d->app[i].s = 0;
            d->n++;
        }
        if (i < d->n)
            d->app[i].s += secs;
    }
    dirty = 1;
}

/* The date, if it has moved on. A date earlier than today's keeps today. */
static void roll(void)
{
    int64_t now = family_now();
    int32_t k = (int32_t)(now / 86400);
    int32_t cur = day[DAYS - 1].key;
    if (k < PLAUSIBLE_KEY) {                /* no date to go by */
        if (!cur && wall_seconds()) {
            set_window(PROVISIONAL_KEY);
            kprintf("family: no date yet: counting under a provisional day\n");
        }
        return;
    }
    if (!cur) {
        set_window(k);
        kprintf("family: counting under day %d\n", (int)k);
        return;
    }
    if (cur < PLAUSIBLE_KEY) {              /* what was counted without a date belongs to today */
        for (int i = 0; i < DAYS; i++)
            day[i].key = k - (DAYS - 1 - i);
        kprintf("family: the date is known: day %d, %u s counted before it kept\n", (int)k, day[DAYS - 1].total);
        save();
        return;
    }
    if (k > cur) {
        if (dirty)
            save();
        advance(k);
        warned_back = 0;
        kprintf("family: new day %d\n", (int)k);
        save();
    } else if (k < cur && !warned_back) {
        warned_back = 1;
        kprintf("family: the clock went back (day %d, today is %d): staying on today\n", (int)k, (int)cur);
    } else if (k == cur) {
        warned_back = 0;
    }
}

void family_poll(void)
{
    uint32_t now = family_host_ms();
    if (!loaded) {
        if (!desktop_started())
            return;
        load();
        last_ms = now;
        real_prev = uptime_ms();
        if (!loaded)
            return;
    }
    uint32_t real = uptime_ms(), gap = real - real_prev;
    real_prev = real;
    if (gap > MAX_STEP_S * 1000) {          /* the shell stalled: that time isn't counted, nor made up for */
        last_ms = now;
        return;
    }
    uint32_t dt = now - last_ms;
    if (dt < 1000)
        return;
    uint32_t secs = dt / 1000;
    last_ms += secs * 1000;
    roll();
    int in_use = desktop_started() && machine_screen_on() && !lockscreen_active() && !setup_active() &&
                 !desktop_family_screen();           /* looking at "time's up" isn't use */
    int on = day[DAYS - 1].key && in_use;
    if (on && secs)
        add(secs, front_app());
    famrules_second(secs, in_use, front_app());
    if (counting_now && !on && dirty)
        save();
    counting_now = on;
    if (anchor_new && seq && day[DAYS - 1].key)
        save();
    else if ((dirty || anchor_new) && day[DAYS - 1].key && now - saved_ms >= SAVE_MS)
        save();
}

/* --- for the rules --- */

int32_t family_today_key(void)
{
    return day[DAYS - 1].key;
}

uint32_t family_today_total(void)
{
    return day[DAYS - 1].total;
}

uint32_t family_today_app(const char *name)
{
    const struct fday *t = &day[DAYS - 1];
    for (int i = 0; i < t->n; i++)
        if (!strcmp(t->app[i].name, name))
            return t->app[i].s;
    return 0;
}

/* --- the report --- */

int family_report(struct k86_family *out)
{
    memset(out, 0, sizeof(*out));
    for (int i = 0; i < DAYS; i++) {
        out->day_s[i] = day[i].total;
        out->weekday[i] = (uint8_t)(day[i].key ? weekday_of(day[i].key) : 0);
    }
    out->today_s = day[DAYS - 1].total;
    out->counting = day[DAYS - 1].key != 0;
    const struct fday *t = &day[DAYS - 1];
    int n = 0;
    uint8_t used[APPS];
    memset(used, 0, sizeof(used));
    for (; n < t->n; n++) {                 /* the most time first */
        int best = -1;
        for (int i = 0; i < t->n; i++)
            if (!used[i] && (best < 0 || t->app[i].s > t->app[best].s))
                best = i;
        used[best] = 1;
        memcpy(out->app[n].name, t->app[best].name, NAME_LEN);
        out->app[n].seconds = t->app[best].s;
    }
    out->napps = n;
    return 0;
}

/* Weather: today's weather and the next three days for a city, from open-meteo.com (no key, no account).
 * Change (in the bar) picks the city from a list; Refresh asks again. Drawn with the apps' kit (sdk/ui.h). The numbers come from a small helper, this same
 * program started as `weather --fetch` (no window): it asks the internet, writes /dev/shm/lkx-weather and
 * exits, so a slow network never holds the screen. The home screen's Weather widget starts it the same way
 * and shows what it left there. The city is kept in /extras/weather.cfg.
 *
 * libcurl is loaded with dlopen, as R3lay does. Temperatures are kept in tenths of a degree: no floating
 * point. */
#include <dlfcn.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "kernel/text.h"
#include "kernel/theme.h"
#include "kernel/widget.h"
#include "kernel/wxicon.h"
#include "sdk/kern86.h"
#include "sdk/ui.h"

#define STATE_FILE "/dev/shm/lkx-weather"
#define STATE_TMP "/dev/shm/lkx-weather.tmp"
#define CONFIG_FILE "/extras/weather.cfg"
#define STALE_S 1200                    /* data older than this is asked for again */
#define DAYS 4

struct city {
    const char *name;
    int lat, lon;                       /* ten-thousandths of a degree */
};
static const struct city cities[] = {
    { "London", 515072, -1276 },        { "Manchester", 534808, -22426 },  { "Birmingham", 524862, -18904 },
    { "Leeds", 538008, -15491 },        { "Liverpool", 534084, -29916 },   { "Bristol", 514545, -25879 },
    { "Sheffield", 533811, -14701 },    { "Newcastle", 549783, -16178 },   { "Nottingham", 529548, -11581 },
    { "Glasgow", 558642, -42518 },      { "Edinburgh", 559533, -31883 },   { "Aberdeen", 571497, -20943 },
    { "Cardiff", 514816, -31791 },      { "Belfast", 545973, -59301 },     { "Dublin", 533498, -62603 },
    { "Paris", 488566, 23522 },         { "Berlin", 525200, 134050 },      { "Madrid", 404168, -37038 },
    { "Rome", 419028, 124964 },         { "New York", 407128, -740060 },   { "Los Angeles", 340522, -1182437 },
    { "Toronto", 436532, -793832 },     { "Tokyo", 356762, 1396503 },      { "Dubai", 252048, 552708 },
    { "Delhi", 286139, 772090 },        { "Lagos", 65244, 33792 },         { "Cape Town", -339249, 184241 },
    { "Sydney", -338688, 1512093 },
};
#define NCITIES ((int)(sizeof(cities) / sizeof(cities[0])))

struct wx {
    int ok;
    long when;                          /* when it was fetched (time()) */
    char city[32];
    int temp, code, day;                /* tenths of a degree; WMO code; 1 daytime */
    int hi[DAYS], lo[DAYS], dcode[DAYS];
};

static int cur_lat = 515072, cur_lon = -1276;
static char cur_city[32] = "London";

/* --- the city, kept ------------------------------------------------------------------------------ */

static void load_config(void)
{
    FILE *f = fopen(CONFIG_FILE, "r");
    if (!f)
        return;
    int lat, lon;
    char name[32];
    if (fscanf(f, "%d %d %31[^\n]", &lat, &lon, name) == 3) {
        cur_lat = lat;
        cur_lon = lon;
        memcpy(cur_city, name, sizeof(cur_city));
    }
    fclose(f);
}

static void save_config(void)
{
    FILE *f = fopen(CONFIG_FILE, "w");
    if (!f)
        return;
    fprintf(f, "%d %d %s\n", cur_lat, cur_lon, cur_city);
    fclose(f);
}

/* --- the numbers, as open-meteo sends them --------------------------------------------------------- */

/* "-3.4" -> -34 (tenths), "12" -> 120. The characters used, 0 if it isn't a number. */
static int parse_tenths(const char *p, int *out)
{
    const char *s = p;
    int neg = 0, v = 0, frac = 0;
    if (*p == '-') {
        neg = 1;
        p++;
    }
    if (*p < '0' || *p > '9')
        return 0;
    while (*p >= '0' && *p <= '9')
        v = v * 10 + (*p++ - '0');
    if (*p == '.') {
        p++;
        if (*p >= '0' && *p <= '9')
            frac = *p - '0';
        while (*p >= '0' && *p <= '9')
            p++;
    }
    v = v * 10 + frac;
    *out = neg ? -v : v;
    return (int)(p - s);
}

/* The array `key` of numbers (tenths) inside `where`, up to n of them. */
static int parse_array(const char *where, const char *key, int *out, int n)
{
    char pat[48];
    snprintf(pat, sizeof(pat), "\"%s\":[", key);
    const char *p = strstr(where, pat);
    if (!p)
        return 0;
    p += strlen(pat);
    int k = 0;
    while (k < n) {
        int len = parse_tenths(p, &out[k]);
        if (!len)
            break;
        k++;
        p += len;
        if (*p != ',')
            break;
        p++;
    }
    return k;
}

static int parse_value(const char *where, const char *key, int *out)
{
    char pat[48];
    snprintf(pat, sizeof(pat), "\"%s\":", key);
    const char *p = strstr(where, pat);
    return p && parse_tenths(p + strlen(pat), out) ? 1 : 0;
}

static int parse_reply(const char *js, struct wx *w)
{
    const char *cur = strstr(js, "\"current\":{"), *day = strstr(js, "\"daily\":{");
    int code10, day10;
    if (!cur || !day || !parse_value(cur, "temperature_2m", &w->temp) || !parse_value(cur, "weather_code", &code10))
        return -1;
    w->code = code10 / 10;
    w->day = parse_value(cur, "is_day", &day10) ? day10 / 10 : 1;
    int codes[DAYS];
    int nh = parse_array(day, "temperature_2m_max", w->hi, DAYS);
    int nl = parse_array(day, "temperature_2m_min", w->lo, DAYS);
    int nc = parse_array(day, "weather_code", codes, DAYS);
    if (nh < 1 || nl < 1 || nc < 1)
        return -1;
    for (int i = 0; i < DAYS; i++)
        w->dcode[i] = i < nc ? codes[i] / 10 : w->code;
    w->ok = 1;
    return 0;
}

/* --- the file the shell's widget reads ------------------------------------------------------------- */

static void write_state(const struct wx *w)
{
    FILE *f = fopen(STATE_TMP, "w");
    if (!f)
        return;
    fprintf(f, "ok %ld\n%s\n%d %d %d\n", w->when, w->city, w->temp, w->code, w->day);
    for (int i = 0; i < DAYS; i++)
        fprintf(f, "%d %d %d\n", w->hi[i], w->lo[i], w->dcode[i]);
    fclose(f);
    rename(STATE_TMP, STATE_FILE);
}

static int read_state(struct wx *w)
{
    memset(w, 0, sizeof(*w));
    FILE *f = fopen(STATE_FILE, "r");
    if (!f)
        return -1;
    int bad = 0;
    char head[8];
    if (fscanf(f, "%7s %ld\n", head, &w->when) != 2 || strcmp(head, "ok"))
        bad = 1;
    if (!bad && !fgets(w->city, sizeof(w->city), f))
        bad = 1;
    if (!bad) {
        size_t n = strlen(w->city);
        while (n && (w->city[n - 1] == '\n' || w->city[n - 1] == '\r'))
            w->city[--n] = '\0';
        if (fscanf(f, "%d %d %d", &w->temp, &w->code, &w->day) != 3)
            bad = 1;
    }
    for (int i = 0; !bad && i < DAYS; i++)
        if (fscanf(f, "%d %d %d", &w->hi[i], &w->lo[i], &w->dcode[i]) != 3)
            bad = 1;
    fclose(f);
    w->ok = !bad;
    return bad ? -1 : 0;
}

/* --- asking the internet (the helper, `weather --fetch`) ---------------------------------------------- */

struct body {
    char *p;
    size_t n, max;
};

static size_t on_data(char *p, size_t size, size_t count, void *user)
{
    struct body *b = user;
    size_t n = size * count;
    if (b->n + n + 1 > b->max)
        return 0;
    memcpy(b->p + b->n, p, n);
    b->n += n;
    b->p[b->n] = '\0';
    return n;
}

static int http_get(const char *url, char *out, size_t max)
{
    static const char *const names[] = { "libcurl.so.4", "libcurl-gnutls.so.4", "libcurl.so" };
    void *lib = 0;
    for (unsigned i = 0; !lib && i < sizeof(names) / sizeof(names[0]); i++)
        lib = dlopen(names[i], RTLD_NOW);
    if (!lib)
        return -1;
    int (*global_init)(long);
    void *(*easy_init)(void);
    int (*easy_setopt)(void *, long, ...);
    int (*easy_perform)(void *);
    int (*easy_getinfo)(void *, int, ...);
    void (*easy_cleanup)(void *);
#define LOAD(var, name) if (!(*(void **)&var = dlsym(lib, name))) return -1
    LOAD(global_init, "curl_global_init");
    LOAD(easy_init, "curl_easy_init");
    LOAD(easy_setopt, "curl_easy_setopt");
    LOAD(easy_perform, "curl_easy_perform");
    LOAD(easy_getinfo, "curl_easy_getinfo");
    LOAD(easy_cleanup, "curl_easy_cleanup");
#undef LOAD
    global_init(3L);
    void *h = easy_init();
    if (!h)
        return -1;
    struct body b = { out, 0, max };
    out[0] = '\0';
    easy_setopt(h, 10002L, url);                /* URL */
    easy_setopt(h, 20011L, on_data);            /* WRITEFUNCTION */
    easy_setopt(h, 10001L, &b);                 /* WRITEDATA */
    easy_setopt(h, 13L, 20L);                   /* TIMEOUT */
    easy_setopt(h, 78L, 8L);                    /* CONNECTTIMEOUT */
    easy_setopt(h, 99L, 1L);                    /* NOSIGNAL */
    easy_setopt(h, 10018L, "LiteKernGo-Weather/1.0");
    easy_setopt(h, 10097L, "/etc/ssl/certs");   /* CAPATH */
    int res = easy_perform(h);
    long status = 0;
    if (!res)
        easy_getinfo(h, 0x200002, &status);
    easy_cleanup(h);
    return !res && status == 200 ? 0 : -1;
}

static void fmt_deg(char *out, int v)
{
    int a = v < 0 ? -v : v;
    sprintf(out, "%s%d.%04d", v < 0 ? "-" : "", a / 10000, a % 10000);
}

/* `weather --fetch`: no window. 0 when it left fresh numbers. */
static int fetch_main(void)
{
    static char reply[16384];
    char url[400], lat[16], lon[16];
    load_config();
    fmt_deg(lat, cur_lat);
    fmt_deg(lon, cur_lon);
    snprintf(url, sizeof(url),
             "https://api.open-meteo.com/v1/forecast?latitude=%s&longitude=%s&current=temperature_2m,weather_code,is_day"
             "&daily=weather_code,temperature_2m_max,temperature_2m_min&forecast_days=%d&timezone=auto",
             lat, lon, DAYS);
    struct wx w;
    memset(&w, 0, sizeof(w));
    if (http_get(url, reply, sizeof(reply)) || parse_reply(reply, &w))
        return 1;
    memcpy(w.city, cur_city, sizeof(w.city));
    w.when = (long)time(0);
    write_state(&w);
    return 0;
}

/* --- the window ------------------------------------------------------------------------------------ */

#define CARD_H 300
#define ID_REFRESH 1
#define ID_CITY 100                     /* a city's row: ID_CITY + its place in cities[] */

static struct k86_window win;
static struct gfx_surface whole, canvas;        /* the window; what's under the bar */
static struct ui_list list;
static struct wx wx;
static pid_t fetch_pid;                 /* the helper that's asking, or 0 */
static uint32_t fetch_started;
static int picking;                     /* the city list is up */
static int fetch_failed;
static char bar_shown[48];              /* what the bar says now, so it's set again only when that changes */
static int bar_back_shown = -1;

static const char *const day_names[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };

static int whole_deg(int tenths)        /* tenths of a degree -> whole degrees, rounded */
{
    return tenths >= 0 ? (tenths + 5) / 10 : -((-tenths + 5) / 10);
}

static void start_fetch(void)
{
    if (fetch_pid > 0)
        return;
    char self[256];
    ssize_t n = readlink("/proc/self/exe", self, sizeof(self) - 1);
    if (n <= 0)
        return;
    self[n] = '\0';
    pid_t pid = fork();
    if (pid < 0)
        return;
    if (!pid) {
        for (int fd = 3; fd < 64; fd++)         /* not the app's link to the shell */
            close(fd);
        execl(self, self, "--fetch", (char *)0);
        _exit(127);
    }
    fetch_pid = pid;
    fetch_started = k86_uptime_ms();
    fetch_failed = 0;
}

/* Today: the icon, the temperature, the sky and the day's high and low, on the card. */
static void draw_now(struct gfx_surface *s, struct gfx_rect r, int arg, int lit)
{
    (void)arg;
    (void)lit;
    const struct theme *t = theme_get();
    int cat = wx_category(wx.code);
    if (t->light)                       /* a white cloud wouldn't show on a white card: a sky colour */
        gfx_fill_round_rect(s, r.x, r.y, r.w, r.h, UI_RADIUS, 0xc6d6ee);
    wx_draw(s, r.x + 166, r.y + r.h / 2, 100, cat, !wx.day);
    char deg[24];
    snprintf(deg, sizeof(deg), "%d\xb0", whole_deg(wx.temp));
    text_draw(s, r.x + 336, r.y + 36, deg, TEXT_LARGE, t->fg);
    text_draw_fit(s, r.x + 336, r.y + 116, wx_text(cat), r.w - 336 - UI_PAD, TEXT_HEADING, t->fg);
    char hl[64];
    snprintf(hl, sizeof(hl), "High %d\xb0   Low %d\xb0", whole_deg(wx.hi[0]), whole_deg(wx.lo[0]));
    text_draw_fit(s, r.x + 336, r.y + 180, hl, r.w - 336 - UI_PAD, TEXT_BODY, t->fg_dim);
}

/* The next days: the name, a small icon, the high and the low, as rows in one card. */
static void draw_days(struct gfx_surface *s, struct gfx_rect r, int arg, int lit)
{
    (void)arg;
    (void)lit;
    const struct theme *t = theme_get();
    struct k86_time now;
    int wd = k86_time(&now) ? 0 : now.weekday;
    for (int i = 1; i < DAYS; i++) {
        int y = r.y + (i - 1) * UI_ROW_H, cy = y + UI_ROW_H / 2;
        if (i > 1)
            gfx_fill_rect(s, r.x + UI_PAD, y, r.w - UI_PAD, 1, ui_divider_colour());
        text_draw(s, r.x + UI_PAD, cy - text_height(TEXT_BODY) / 2, i == 1 ? "Tomorrow" : day_names[(wd + i) % 7],
                  TEXT_BODY, t->fg);
        wx_draw(s, r.x + r.w / 2 + 20, cy, 34, wx_category(wx.dcode[i]), 0);
        char hi[24], lo[24];
        snprintf(hi, sizeof(hi), "%d\xb0", whole_deg(wx.hi[i]));
        snprintf(lo, sizeof(lo), "%d\xb0", whole_deg(wx.lo[i]));
        int right = r.x + r.w - UI_PAD;
        text_draw(s, right - text_width(lo, TEXT_BODY), cy - text_height(TEXT_BODY) / 2, lo, TEXT_BODY, t->fg_dim);
        text_draw(s, right - 90 - text_width(hi, TEXT_BODY), cy - text_height(TEXT_BODY) / 2, hi, TEXT_BODY, t->fg);
    }
}

/* Nothing to show yet: a card with the reason. */
static void draw_empty(struct gfx_surface *s, struct gfx_rect r, int arg, int lit)
{
    (void)arg;
    (void)lit;
    const struct theme *t = theme_get();
    const char *title = fetch_pid > 0 ? "Getting the weather" : "No weather yet";
    const char *line = fetch_pid > 0 ? "One moment." : fetch_failed ? "Check the Wi-Fi, then Refresh." : "Refresh to ask for it.";
    int y = r.y + (r.h - text_height(TEXT_HEADING) - 12 - text_height(TEXT_BODY)) / 2;
    text_draw(s, r.x + (r.w - text_width(title, TEXT_HEADING)) / 2, y, title, TEXT_HEADING, t->fg);
    text_draw(s, r.x + (r.w - text_width(line, TEXT_BODY)) / 2, y + text_height(TEXT_HEADING) + 12, line, TEXT_BODY,
              t->fg_dim);
}

static char foot[96];

static void build_main(void)
{
    ui_clear(&list, canvas.w);
    if (wx.ok) {
        ui_target(&list, ui_block(&list, CARD_H), UI_NONE, draw_now, 0);
        ui_caption(&list, "Next days");
        ui_target(&list, ui_block(&list, (DAYS - 1) * UI_ROW_H), UI_NONE, draw_days, 0);
    } else {
        ui_target(&list, ui_block(&list, 220), UI_NONE, draw_empty, 0);
    }
    ui_add(&list, (struct ui_row){ .kind = UI_ACTION, .id = ID_REFRESH, .label = "Refresh" });
    if (wx.ok) {
        long age = (long)time(0) - wx.when;
        if (age < 90)
            snprintf(foot, sizeof(foot), "Updated just now. Weather from open-meteo.com.");
        else
            snprintf(foot, sizeof(foot), "Updated %ld min ago. Weather from open-meteo.com.", age / 60);
        ui_note(&list, foot, 0);
    }
}

static void build_cities(void)
{
    ui_clear(&list, canvas.w);
    for (int i = 0; i < NCITIES; i++)
        ui_add(&list, (struct ui_row){ .kind = UI_CHOICE, .id = ID_CITY + i, .label = cities[i].name,
                                       .on = !strcmp(cities[i].name, cur_city) });
}

/* The bar says the city and has Change; on the city list it says so and has a back button. */
static void set_bar(void)
{
    char title[48];
    if (picking)
        snprintf(title, sizeof(title), "Choose a city");
    else
        snprintf(title, sizeof(title), "%s", wx.ok ? wx.city : cur_city);
    if (strcmp(title, bar_shown) || bar_back_shown != picking) {
        snprintf(bar_shown, sizeof(bar_shown), "%s", title);
        bar_back_shown = picking;
        ui_bar_set(title, picking);
        if (!picking)
            ui_bar_action("Change");
    }
}

static void draw_all(void)
{
    k86_loading(!picking && fetch_pid > 0);
    set_bar();
    if (picking)
        build_cities();
    else
        build_main();
    ui_draw(&list, &canvas);
    ui_present_page(0);
}

static void reload(void)
{
    read_state(&wx);
}

static void need_fresh(void)
{
    long age = (long)time(0) - wx.when;
    if (!wx.ok || age > STALE_S || strcmp(wx.city, cur_city))
        start_fetch();
}

static void set_timer(void)
{
    k86_timer_set(fetch_pid > 0 ? 500 : ui_gliding(&list) ? 16 : 30000);
}

static void on_timer(void)
{
    if (fetch_pid > 0) {
        int st = 0;
        if (waitpid(fetch_pid, &st, WNOHANG) == fetch_pid) {
            fetch_pid = 0;
            fetch_failed = !(WIFEXITED(st) && WEXITSTATUS(st) == 0);
            read_state(&wx);
        } else if (k86_uptime_ms() - fetch_started > 30000) {
            kill(fetch_pid, SIGKILL);
            fetch_failed = 1;
        }
        draw_all();
    } else if (ui_gliding(&list)) {
        ui_tick(&list, k86_uptime_ms());
        draw_all();
    } else if (!picking) {
        reload();
        need_fresh();
        draw_all();
    }
    set_timer();
}

static void show_cities(int on)
{
    picking = on;
    ui_reset(&list);
    k86_back_wanted(on);
    draw_all();
    set_timer();
}

static void choose(int i)
{
    cur_lat = cities[i].lat;
    cur_lon = cities[i].lon;
    snprintf(cur_city, sizeof(cur_city), "%s", cities[i].name);
    save_config();
    memset(&wx, 0, sizeof(wx));
    unlink(STATE_FILE);
    start_fetch();
    show_cities(0);
}

static void resize(int w, int h)
{
    whole.w = w;
    whole.h = h;
    ui_bind(&whole);
    canvas = ui_body();
    bar_back_shown = -1;                /* the bar is drawn again */
}

static void on_pointer(struct k86_event *ev)
{
    enum ui_tapped tapped;
    if (ui_bar_pointer(ev, &tapped)) {
        if (tapped == UI_TAPPED_ACTION && !picking)
            show_cities(1);
        else if (tapped == UI_TAPPED_BACK && picking)
            show_cities(0);
        return;
    }
    ev->y -= UI_BAR_H;
    int id = ui_pointer(&list, ev);
    if (id == ID_REFRESH) {
        start_fetch();
        draw_all();
    } else if (id >= ID_CITY && id < ID_CITY + NCITIES) {
        choose(id - ID_CITY);
        return;
    } else if (list.dirty || ui_gliding(&list)) {
        draw_all();
    }
    set_timer();
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "--fetch"))
        return fetch_main();
    if (k86_window_open(&win))
        return 1;
    whole = (struct gfx_surface){ win.canvas, win.w, win.h, win.stride };
    k86_window_bare(1);                         /* no header bar of the shell's: ui.c draws ours */
    resize(win.w, win.h);
    ui_reset(&list);
    load_config();
    read_state(&wx);
    need_fresh();
    draw_all();
    set_timer();
    for (;;) {
        struct k86_event ev;
        if (k86_wait_event(&ev))
            return 1;
        switch (ev.type) {
        case K86_EVENT_POINTER:
            on_pointer(&ev);
            break;
        case K86_EVENT_TIMER:
            on_timer();
            break;
        case K86_EVENT_SCROLL:
            ui_wheel(&list, ev.id);
            if (list.dirty)
                draw_all();
            break;
        case K86_EVENT_KEY:
            if (picking && ev.key.pressed && ev.key.key == KEY_ESC)
                show_cities(0);
            break;
        case K86_EVENT_THEME:
            draw_all();
            break;
        case K86_EVENT_RESIZE:
            resize(ev.x, ev.y);
            draw_all();
            break;
        case K86_EVENT_CLOSE:
            if (fetch_pid > 0)
                kill(fetch_pid, SIGKILL);
            return 0;
        default:
            break;
        }
    }
}

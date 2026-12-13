/* LiteKern Go — Task Manager: what's running, and what it uses.
 *
 * The phone's memory at the top (in use, as a bar: the apps, the system,
 * free), then each running app: in front or in the background, its memory,
 * its share of the processor and how long it's been running, refreshed
 * every second (SYS_TASKS). Stop ends one at once, after asking (anything
 * not saved in it is lost; SYS_TASK_STOP); the Task Manager itself can't be.
 * Drawn with the apps' kit (sdk/ui.h): a bar, a memory card and the apps as
 * rows with their own icons; a tap on a row asks to end it. The list scrolls
 * with a drag and glides after a flick. Actions are logged
 * ("user: taskmgr: ...") for the tests. */
#include "kernel/string.h"
#include "kernel/text.h"
#include "kernel/theme.h"
#include "kernel/widget.h"
#include "sdk/kern86.h"
#include "sdk/ui.h"

#define REFRESH_MS 1000
#define TICK_MS 16
#define ID_TASK 100                     /* a running app's row: ID_TASK + its place in tasks[] */

static struct k86_window win;
static struct gfx_surface whole, canvas;        /* the window; what's under the bar */
static struct ui_list list;
static struct k86_task tasks[K86_TASKS_MAX];
static int ntasks;
static struct k86_meminfo mem;
static uint32_t next_refresh;

static int32_t asking_id;               /* the app End asks about */
static int asking;
static char asking_name[32];

/* The apps' icons (SYS_TASK_ICON), fetched once per app. */
static struct {
    int32_t id;
    int state;                          /* 1 have it, -1 none */
    uint32_t px[K86_ICON * K86_ICON];
} icons[K86_TASKS_MAX];
static struct wg_dialog dialog;
static char question[64];
static char subs[K86_TASKS_MAX][72];

static void copy(char *dst, const char *src, int size)
{
    int n = 0;
    for (; src[n] && n < size - 1; n++)
        dst[n] = src[n];
    dst[n] = '\0';
}

static char *num(char *p, uint32_t v)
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

/* "34 MB", "1.2 GB". */
static void size_text(char *out, uint32_t kib)
{
    char *p = out;
    if (kib >= 1024 * 1024) {
        uint32_t tenths = (kib * 10u + 512u * 1024u) / (1024u * 1024u);
        p = num(p, tenths / 10);
        *p++ = '.';
        p = num(p, tenths % 10);
        copy(p, " GB", 4);
    } else {
        p = num(p, (kib + 512) / 1024);
        copy(p, " MB", 4);
    }
}

static void append(char *dst, const char *src, int size)
{
    int n = (int)strlen(dst);
    copy(dst + n, src, size - n);
}

/* --- icons --------------------------------------------------------------------------------- */

/* An app's icon (the home screen's), else its initial on a colour of its own, made into the same sort of picture. */
static const uint32_t *icon_of(const struct k86_task *k)
{
    int slot = -1;
    for (int i = 0; i < K86_TASKS_MAX && slot < 0; i++)
        if (icons[i].state && icons[i].id == k->id)
            slot = i;
    for (int i = 0; i < K86_TASKS_MAX && slot < 0; i++)
        if (!icons[i].state) {
            slot = i;
            icons[i].id = k->id;
            icons[i].state = k86_task_icon(k->id, icons[i].px) ? -1 : 1;
            if (icons[i].state < 0) {
                static const uint32_t colours[] = { 0x3584e4, 0x2ec27e, 0xe66100, 0x9141ac, 0xc01c28, 0x1c71d8, 0x26a269 };
                uint32_t h = 0;
                for (const char *p = k->name; *p; p++)
                    h = h * 31 + (uint8_t)*p;
                struct gfx_surface tile = { icons[i].px, K86_ICON, K86_ICON, K86_ICON };
                memset(icons[i].px, 0, sizeof(icons[i].px));
                gfx_fill_round_rect(&tile, 0, 0, K86_ICON, K86_ICON, 28, colours[h % 7]);
                char initial[2] = { k->name[0], 0 };
                text_draw(&tile, (K86_ICON - text_width(initial, TEXT_LARGE)) / 2,
                          (K86_ICON - text_height(TEXT_LARGE)) / 2, initial, TEXT_LARGE, 0xffffff);
                for (int n = 0; n < K86_ICON * K86_ICON; n++)       /* what was drawn on is opaque */
                    if (icons[i].px[n] & 0xffffff)
                        icons[i].px[n] |= 0xff000000u;
                icons[i].state = 1;
            }
        }
    return slot >= 0 && icons[slot].state > 0 ? icons[slot].px : 0;
}

/* --- drawing -------------------------------------------------------------------------------- */

static int mem_h(void)
{
    return UI_PAD + text_height(TEXT_BODY) + 8 + text_height(TEXT_LARGE) + 20 + 24 + 16 + text_height(TEXT_SMALL) + UI_PAD;
}

/* The memory card: in use now, then a bar of the apps, the system and what's free. */
static void draw_mem(struct gfx_surface *s, struct gfx_rect r, int arg, int lit)
{
    (void)arg;
    (void)lit;
    const struct theme *t = theme_get();
    int x = r.x + UI_PAD, iw = r.w - 2 * UI_PAD, y = r.y;
    text_draw(s, x, y + UI_PAD, "Memory", TEXT_BODY, t->fg_dim);
    uint32_t used = mem.total_kib > mem.available_kib ? mem.total_kib - mem.available_kib : 0, apps = 0;
    for (int i = 0; i < ntasks; i++)
        apps += tasks[i].memory_kib;
    char line[96], a[24], b[24];
    size_text(a, used);
    size_text(b, mem.total_kib);
    int ly = y + UI_PAD + text_height(TEXT_BODY) + 8;
    text_draw(s, x, ly, a, TEXT_LARGE, t->fg);
    copy(line, "of ", sizeof(line));
    append(line, b, sizeof(line));
    append(line, " in use", sizeof(line));
    text_draw(s, x + text_width(a, TEXT_LARGE) + 24, ly + text_height(TEXT_LARGE) - text_height(TEXT_BODY) - 8, line,
              TEXT_BODY, t->fg_dim);
    int by = ly + text_height(TEXT_LARGE) + 20;
    gfx_fill_round_rect(s, x, by, iw, 24, 12, t->light ? 0xe2e2e6 : 0x55555a);
    if (mem.total_kib) {
        int wa = (int)((uint64_t)iw * apps / mem.total_kib), wu = (int)((uint64_t)iw * used / mem.total_kib);
        if (wu > iw)
            wu = iw;
        if (wa > wu)
            wa = wu;
        if (wu >= 24)
            gfx_fill_round_rect(s, x, by, wu, 24, 12, gfx_mix(t->accent_bg, ui_card_colour(), 110));
        if (wa >= 24)
            gfx_fill_round_rect(s, x, by, wa, 24, 12, t->accent_bg);
    }
    char sa[24], ss[24], sf[24];
    size_text(sa, apps);
    size_text(ss, used > apps ? used - apps : 0);
    size_text(sf, mem.available_kib);
    copy(line, "Apps ", sizeof(line));
    append(line, sa, sizeof(line));
    append(line, "   System ", sizeof(line));
    append(line, ss, sizeof(line));
    append(line, "   Free ", sizeof(line));
    append(line, sf, sizeof(line));
    text_draw_fit(s, x, by + 24 + 16, line, iw, TEXT_SMALL, t->fg_dim);
}

static char running_caption[24];

static void build(void)
{
    ui_clear(&list, canvas.w);
    ui_target(&list, ui_block(&list, mem_h()), UI_NONE, draw_mem, 0);
    copy(running_caption, "Running, ", sizeof(running_caption));
    num(running_caption + strlen(running_caption), (uint32_t)ntasks);
    ui_caption(&list, running_caption);
    for (int i = 0; i < ntasks; i++) {
        const struct k86_task *k = &tasks[i];
        char c[16] = "";
        char *p = num(c, k->cpu_permille / 10);
        if (k->cpu_permille < 100 && k->cpu_permille % 10) {
            *p++ = '.';
            num(p, k->cpu_permille % 10);
        }
        char m[24];
        size_text(m, k->memory_kib);
        copy(subs[i], k->flags & K86_TASK_FRONT ? "In front, " : "In the background, ", sizeof(subs[i]));
        append(subs[i], c, sizeof(subs[i]));
        append(subs[i], "% CPU, ", sizeof(subs[i]));
        append(subs[i], m, sizeof(subs[i]));
        int self = k->flags & K86_TASK_SELF;
        ui_add(&list, (struct ui_row){ .kind = UI_VALUE, .id = self ? UI_NONE : ID_TASK + i, .label = k->name,
                                       .sub = subs[i], .value = self ? "This app" : "End", .icon_px = icon_of(k),
                                       .quiet = self });
    }
    if (ntasks)
        ui_note(&list, "Ending an app closes it without saving.", 0);
}

static void draw(void)
{
    build();
    ui_draw(&list, &canvas);
    if (asking) {
        wg_dialog_layout(&dialog, canvas.w, canvas.h);
        wg_dialog_show(&canvas, &dialog);
    }
    ui_present_page(asking ? WG_DIALOG_DIM(dialog.appear) : 0);
}

/* --- doing ---------------------------------------------------------------------------------------- */

static void refresh(void)
{
    int n = k86_tasks(tasks, K86_TASKS_MAX, &mem);
    ntasks = n < 0 ? 0 : n;
    next_refresh = k86_uptime_ms() + REFRESH_MS;
}

static void ask(int i)
{
    asking = 1;
    asking_id = tasks[i].id;
    copy(asking_name, tasks[i].name, sizeof(asking_name));
    copy(question, "End ", sizeof(question));
    append(question, asking_name, sizeof(question));
    append(question, "?", sizeof(question));
    wg_dialog_init(&dialog, question, "Anything not saved in it will be lost.", "End", WG_BUTTON_DESTRUCTIVE, 0);
    wg_dialog_layout(&dialog, canvas.w, canvas.h);
    dialog.appear = 0;                      /* it fades in, the card rising */
    wg_animate(&dialog.appear, 0, 256, 180, draw, k86_uptime_ms);
}

static void stop(void)
{
    asking = 0;
    int err = k86_task_stop(asking_id);
    k86_logf("taskmgr: stop %s: %s", asking_name, err ? "refused" : "done");
    refresh();
    draw();
}

static void dialog_result(int r)
{
    if (r == 0) {
        asking = 0;
        draw();
    } else if (r > 0) {
        stop();
    } else if (dialog.dirty) {
        wg_dialog_draw(&canvas, &dialog);
        ui_present(dialog.r.x, dialog.r.y, dialog.r.w, dialog.r.h);
    }
}

static void resize(int w, int h)
{
    whole.w = w;
    whole.h = h;
    ui_bind(&whole);
    canvas = ui_body();
}

static void timer(void)
{
    uint32_t now = k86_uptime_ms();
    if (ui_gliding(&list)) {                /* gliding after a flick, slowing down */
        ui_tick(&list, now);
        draw();
    } else if (!asking && (int32_t)(now - next_refresh) >= 0) {
        refresh();
        draw();
    }
    k86_timer_set(ui_gliding(&list) ? TICK_MS : REFRESH_MS / 4);
}

int main(void)
{
    if (k86_window_open(&win))
        return 1;
    whole = (struct gfx_surface){ win.canvas, win.w, win.h, win.stride };
    k86_window_bare(1);                         /* no header bar of the shell's: ui.c draws ours */
    resize(win.w, win.h);
    ui_bar_set("Task Manager", 0);
    ui_reset(&list);
    refresh();
    draw();
    k86_logf("taskmgr: open, %d app%s running", ntasks, ntasks == 1 ? "" : "s");
    k86_timer_set(REFRESH_MS / 4);
    for (;;) {
        struct k86_event ev;
        k86_back_wanted(asking);
        if (k86_wait_event(&ev))
            return 1;
        switch (ev.type) {
        case K86_EVENT_POINTER: {
            enum ui_tapped tapped;
            if (ui_bar_pointer(&ev, &tapped))
                break;
            ev.y -= UI_BAR_H;
            if (asking) {
                struct wg_pointer p = wg_pointer_make(ev.x, ev.y, ev.buttons, ev.changed, ev.time_ms);
                dialog_result(wg_dialog_pointer(&dialog, &p));
                break;
            }
            int id = ui_pointer(&list, &ev);
            if (id >= ID_TASK && id < ID_TASK + ntasks) {
                ask(id - ID_TASK);
            } else if (list.dirty || ui_gliding(&list)) {
                draw();
            }
            k86_timer_set(ui_gliding(&list) ? TICK_MS : REFRESH_MS / 4);
            break;
        }
        case K86_EVENT_KEY:
            if (ev.key.pressed && asking)
                dialog_result(wg_dialog_key(&dialog, &ev.key));
            break;
        case K86_EVENT_SCROLL:
            ui_wheel(&list, ev.id);
            if (list.dirty)
                draw();
            break;
        case K86_EVENT_TIMER:   timer(); break;
        case K86_EVENT_THEME:   draw(); break;
        case K86_EVENT_RESIZE:  resize(ev.x, ev.y); draw(); break;
        case K86_EVENT_CLOSE:   return 0;
        default:                break;
        }
    }
}

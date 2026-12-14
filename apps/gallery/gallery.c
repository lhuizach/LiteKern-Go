/* LiteKern Go — Gallery: the pictures on the phone, newest first.
 *
 * A grid of square thumbnails (three a row) of the pictures in Pictures,
 * Pictures/Screenshots, Pictures/Camera and Downloads in the home folder.
 * It scrolls with a drag, by the pixel, and keeps going after a flick,
 * slowing down. The thumbnails are made in the background, a few at a
 * time, the ones on screen first. A tap opens a picture fitted to the
 * screen: a swipe sideways goes to the next or previous one, and the
 * buttons under it make it the wallpaper or the lock screen's, or delete
 * it (asked first). Back goes back to the grid, then closes Gallery.
 *
 * Decoding is Files' (apps/files/image.c, picture.c, compiled in here by
 * the one-line files next to this one). Actions are logged ("user:
 * gallery: ...") for the tests. */
#include "kernel/errno.h"
#include "kernel/string.h"
#include "kernel/text.h"
#include "kernel/theme.h"
#include "kernel/widget.h"
#include "sdk/kern86.h"
#include "apps/files/picture.h"
#include "sdk/touch2.h"
#include "sdk/ui.h"
#include "video.h"

#define MAX_PICS 96
#define COLS 3
#define GAP 6
#define SIDE 24                         /* beside the grid */
#define ROUND 18                        /* a thumbnail's corners */
#define BTN_H 84
#define THUMB 220                       /* a thumbnail's side, as drawn on the phone's 720 px */
#define SLOP 24                         /* px a finger moves before it's a drag */
#define SWIPE 80                        /* px sideways that turn to the next picture */
#define FLING_MIN 8                     /* px/s * 256 / 1000 below which a fling stops */
#define TICK_MS 16
#define BACK_ID 1

static const char *const folders[] = { "Pictures", "Pictures/Screenshots", "Pictures/Camera", "Downloads" };
#define NFOLDERS 4

struct pic {
    char dir[K86_PATH_MAX];
    struct k86_dirent e;
    int video;                          /* an AVI from Camera: played, not shown */
    int thumb;                          /* 0 not yet, 1 made, -1 couldn't be */
    int slot;                           /* which of thumbs[] holds its thumbnail: stays with the picture
                                         * when new pictures come in front of it */
};
static struct pic pics[MAX_PICS];
static int npics;
static uint32_t thumbs[MAX_PICS][THUMB * THUMB];

static struct k86_window win;
static struct gfx_surface canvas;
static int vol = -1;
static char home[K86_PATH_MAX];

/* The grid's scrolling: its top in px, and a fling's speed (px per ms, x 256). */
static int scroll, press_x, press_y, scroll0, dragging, pressed = -1;
static int32_t fling;
static uint32_t last_ms;
static int last_y;

/* The viewer. */
static int viewing = -1;                /* the picture shown, or -1: the grid */
static struct wg_button b_lock, b_wall, b_delete, b_send;
static int asking;                      /* Delete's question */
static int pinching;                    /* two fingers are on the picture (the zoom, below) */
static int pinch_update(void);
static struct gfx_rect pic_area(void);
static void pinch_end(void);
static struct wg_dialog dialog;
static char status[96];
static int status_bad;
static struct k86_connekt connekt;      /* LiteConnekt, as last asked */
static uint32_t sending;                /* the picture we sent, until its end is told; 0 none */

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

static void append_number(char *dst, int v, int size)
{
    char digits[12], text[12];
    int n = 0;
    do
        digits[n++] = (char)('0' + v % 10);
    while ((v /= 10) && n < 11);
    for (int i = 0; i < n; i++)
        text[i] = digits[n - 1 - i];
    text[n] = '\0';
    append(dst, text, size);
}

static int connekt_ask(void);
static void send_picture(void);

static void join(char *out, const char *a, const char *b)
{
    int n = (int)strlen(a);
    copy(out, a, K86_PATH_MAX);
    if (n && a[n - 1] != '/')
        out[n++] = '/';
    copy(out + n, b, K86_PATH_MAX - n);
}

/* --- finding the pictures ---------------------------------------------------------------------- */

static int newer(const struct k86_dirent *a, const struct k86_dirent *b)
{
    if (a->date != b->date)
        return a->date > b->date;
    if (a->time != b->time)
        return a->time > b->time;
    return strcmp(a->name, b->name) > 0;    /* screenshots: their names are their times */
}

#define POLL_MS 2000                    /* how often the folders are looked at for new pictures */
static uint32_t pic_sig;                /* what the folders held when they were last scanned */
static uint32_t last_poll;

static uint32_t sig_add(uint32_t h, const struct k86_dirent *e)
{
    for (const char *c = e->name; *c; c++)
        h = h * 31 + (uint8_t)*c;
    return ((h * 31 + e->size) * 31 + e->date) * 31 + e->time;
}

/* A number for what's in the picture folders, made like scan() reads them: cheap, no files opened. */
static uint32_t folders_signature(void)
{
    static struct k86_dirent list[256];
    uint32_t h = 0;
    if (vol < 0)
        return 0;
    int passes = strcmp(home, "/") ? 2 : 1;
    for (int pass = 0; pass < passes; pass++)
        for (int f = 0; f < NFOLDERS; f++) {
            char dir[K86_PATH_MAX];
            join(dir, pass ? "/" : home, folders[f]);
            int n = k86_list(vol, dir, list, 256);
            for (int i = 0; i < n && i < 256; i++)
                if (!list[i].is_dir && picture_named(list[i].name))
                    h = sig_add(h, &list[i]);
        }
    return h;
}

static void scan(void)
{
    static struct k86_dirent list[256];
    static struct pic old[MAX_PICS];
    int nold = npics;
    memcpy(old, pics, sizeof(old[0]) * (size_t)nold);
    npics = 0;
    pic_sig = 0;
    if (vol < 0)
        return;
    /* Once accounts are on (a PIN is set) the home folder is the user's own and starts empty; the
     * pictures taken before are in the shared folders at the top, so those are looked in too. */
    int passes = strcmp(home, "/") ? 2 : 1;
    for (int pass = 0; pass < passes; pass++)
        for (int f = 0; f < NFOLDERS; f++) {
            char dir[K86_PATH_MAX];
            join(dir, pass ? "/" : home, folders[f]);
            int n = k86_list(vol, dir, list, 256);
            for (int i = 0; i < n && i < 256; i++) {
                if (list[i].is_dir || !(picture_named(list[i].name) || video_named(list[i].name)))
                    continue;
                pic_sig = sig_add(pic_sig, &list[i]);
                int k = npics < MAX_PICS ? npics++ : MAX_PICS - 1;
                if (k == MAX_PICS - 1 && !newer(&list[i], &pics[k].e))
                    continue;               /* full: only newer ones push the oldest out */
                struct pic p;
                copy(p.dir, dir, sizeof(p.dir));
                p.e = list[i];
                p.video = video_named(list[i].name);
                p.thumb = 0;
                p.slot = -1;
                while (k > 0 && newer(&p.e, &pics[k - 1].e)) {   /* newest first */
                    pics[k] = pics[k - 1];
                    k--;
                }
                pics[k] = p;
            }
        }
    /* A picture that was there before keeps its thumbnail; a new one gets a free slot. */
    unsigned char used[MAX_PICS];
    memset(used, 0, sizeof(used));
    for (int i = 0; i < npics; i++)
        for (int j = 0; j < nold; j++)
            if (!strcmp(pics[i].dir, old[j].dir) && !strcmp(pics[i].e.name, old[j].e.name) &&
                pics[i].e.size == old[j].e.size && pics[i].e.date == old[j].e.date &&
                pics[i].e.time == old[j].e.time && old[j].slot >= 0 && !used[old[j].slot]) {
                pics[i].slot = old[j].slot;
                pics[i].thumb = old[j].thumb;
                used[old[j].slot] = 1;
                break;
            }
    for (int i = 0; i < npics; i++)
        if (pics[i].slot < 0) {
            int sl = 0;
            while (used[sl])
                sl++;
            used[sl] = 1;
            pics[i].slot = sl;
        }
    k86_logf("gallery: %d picture%s", npics, npics == 1 ? "" : "s");
}

/* --- the grid --------------------------------------------------------------------------------------- */

static int tile(void)
{
    return (canvas.w - 2 * SIDE - (COLS - 1) * GAP) / COLS;
}

static int content_h(void)
{
    int rows = (npics + COLS - 1) / COLS;
    return rows * (tile() + GAP);
}

static int max_scroll(void)
{
    int m = content_h() - (canvas.h - UI_BAR_H);
    return m > 0 ? m : 0;
}

static struct gfx_rect tile_rect(int i)
{
    int t = tile();
    return (struct gfx_rect){ SIDE + i % COLS * (t + GAP), UI_BAR_H + i / COLS * (t + GAP) - scroll, t, t };
}

static int tile_at(int x, int y)
{
    int t = tile();
    if (x < SIDE || y < UI_BAR_H)
        return -1;
    x -= SIDE;
    y += scroll - UI_BAR_H;
    int col = x / (t + GAP), row = y / (t + GAP);
    if (col >= COLS || x % (t + GAP) >= t || y % (t + GAP) >= t)
        return -1;
    int i = row * COLS + col;
    return i < npics ? i : -1;
}

static void draw_grid(void)
{
    const struct theme *t = theme_get();
    gfx_fill_rect(&canvas, 0, 0, canvas.w, canvas.h, ui_bg());
    if (!npics) {
        const char *a = "No pictures yet", *b = "Screenshots and photos come here.";
        int cy = canvas.h / 3;
        ui_disc(&canvas, canvas.w / 2, cy, 64, ui_card_colour());
        ui_icon_draw(&canvas, UI_ICON_PICTURE, canvas.w / 2 - UI_ICON_SIZE / 2, cy - UI_ICON_SIZE / 2);
        text_draw(&canvas, (canvas.w - text_width(a, TEXT_HEADING)) / 2, cy + 96, a, TEXT_HEADING, t->fg);
        text_draw(&canvas, (canvas.w - text_width(b, TEXT_BODY)) / 2, cy + 96 + text_height(TEXT_HEADING) + 16, b,
                  TEXT_BODY, t->fg_dim);
    }
    for (int i = 0; i < npics; i++) {
        struct gfx_rect r = tile_rect(i);
        if (r.y + r.h < 0 || r.y > canvas.h)
            continue;
        if (pics[i].thumb == 1) {
            struct gfx_surface th = { thumbs[pics[i].slot], THUMB, THUMB, THUMB };
            if (r.w == THUMB)
                gfx_blit(&canvas, r.x, r.y, &th, 0, 0, THUMB, THUMB);
            else
                gfx_blit_scaled(&canvas, r, &th, (struct gfx_rect){ 0, 0, THUMB, THUMB }, 255, 0);
        } else {
            gfx_fill_rect(&canvas, r.x, r.y, r.w, r.h, gfx_mix(t->fg, t->window_bg, pics[i].thumb < 0 ? 40 : 16));
        }
        if (pics[i].video) {                    /* a round play button in the corner of a video */
            int cx = r.x + r.w - 44, cy = r.y + r.h - 44;
            gfx_fill_circle(&canvas, cx, cy, 30, 0x202020);
            for (int y = -14; y <= 14; y++)
                gfx_fill_rect(&canvas, cx - 6, cy + y, 24 - (y < 0 ? -y : y) * 24 / 14, 1, 0xffffff);
        }
        if (i == pressed)
            gfx_darken(&canvas, r.x, r.y, r.w, r.h, 70);
        ui_round_corners(&canvas, r, ROUND, ui_bg());
    }
    if (max_scroll() > 0) {                 /* where we are */
        int track = canvas.h - UI_BAR_H - 16, thumb = track * (canvas.h - UI_BAR_H) / content_h();
        thumb = thumb < 40 ? 40 : thumb;
        int y = UI_BAR_H + 8 + (track - thumb) * scroll / max_scroll();
        gfx_fill_round_rect(&canvas, canvas.w - 14, y, 6, thumb, 3, gfx_mix(t->fg, t->window_bg, 110));
    }
    ui_present_page(0);                     /* the bar over the top of the grid, and all of it shown */
}

/* Make the next missing thumbnail: one on screen first. 1 if there's more to do. */
static int thumb_step(void)
{
    int pick = -1;
    for (int i = 0; i < npics && pick < 0; i++) {
        struct gfx_rect r = tile_rect(i);
        if (!pics[i].thumb && r.y + r.h >= 0 && r.y <= canvas.h)
            pick = i;
    }
    for (int i = 0; i < npics && pick < 0; i++)
        if (!pics[i].thumb)
            pick = i;
    if (pick < 0)
        return 0;
    const char *why = 0;
    picture_app = 0;                        /* thumbnails: no log line each */
    int ok = pics[pick].video ? !video_thumb(vol, pics[pick].dir, &pics[pick].e, thumbs[pics[pick].slot], THUMB)
                              : !picture_open(vol, pics[pick].dir, &pics[pick].e, &why) &&
                                    !picture_thumb(thumbs[pics[pick].slot], THUMB);
    picture_app = "gallery";
    picture_close();
    pics[pick].thumb = ok ? 1 : -1;
    return 1;
}

static void set_scroll(int s)
{
    int m = max_scroll();
    scroll = s < 0 ? 0 : s > m ? m : s;
}

/* --- the viewer --------------------------------------------------------------------------------------- */

static void header(void)
{
    ui_bar_set(viewing < 0 ? "Gallery" : pics[viewing].video ? "Video" : "Photo", viewing >= 0);
    struct k86_header h;
    memset(&h, 0, sizeof(h));
    copy(h.title, viewing >= 0 ? pics[viewing].e.name : "Gallery", sizeof(h.title));
    if (viewing >= 0) {
        h.nbuttons = 1;
        h.buttons[0].icon = 1;              /* back */
        h.buttons[0].id = BACK_ID;
    }
    k86_header(&h);
}

static int is_video(void)
{
    return viewing >= 0 && viewing < npics && pics[viewing].video;
}

static void layout_viewer(void)
{
    const struct theme *t = theme_get();
    int y = canvas.h - BTN_H - 16, w = (canvas.w - 2 * 24 - 2 * 12) / 3;
    b_send.r = (struct gfx_rect){ 24, y - BTN_H - 12, canvas.w - 2 * 24, BTN_H };
    b_lock.r = (struct gfx_rect){ 24, y, w, BTN_H };
    b_wall.r = (struct gfx_rect){ 24 + w + 12, y, w, BTN_H };
    b_delete.r = (struct gfx_rect){ 24 + 2 * (w + 12), y, w, BTN_H };
    (void)t;
    if (viewing >= 0 && pics[viewing].video)        /* a video can't be a wallpaper: Delete has the row */
        b_delete.r = (struct gfx_rect){ 24, y, canvas.w - 2 * 24, BTN_H };
    if (asking)
        wg_dialog_layout(&dialog, canvas.w, canvas.h);
}

static void button(struct wg_button *b, enum ui_pill style)
{
    const struct theme *t = theme_get();
    if (!b->disabled) {
        ui_pill_draw(&canvas, b->r, b->label, style, b->pressed);
        return;
    }
    gfx_fill_round_rect(&canvas, b->r.x, b->r.y, b->r.w, b->r.h, b->r.h / 2, ui_card_colour());
    text_draw(&canvas, b->r.x + (b->r.w - text_width(b->label, TEXT_HEADING)) / 2,
              b->r.y + (b->r.h - text_height(TEXT_HEADING)) / 2, b->label, TEXT_HEADING, t->fg_dim);
}

static void buttons(void)
{
    button(&b_send, UI_PILL_SECONDARY);
    if (!is_video()) {
        button(&b_lock, UI_PILL_SECONDARY);
        button(&b_wall, UI_PILL_PRIMARY);
    }
    button(&b_delete, UI_PILL_DANGER);
}

static void draw_viewer(void)
{
    const struct theme *t = theme_get();
    gfx_fill_rect(&canvas, 0, 0, canvas.w, canvas.h, t->window_bg);
    if (status[0])
        text_draw_fit(&canvas, 24, b_send.r.y - text_height(TEXT_SMALL) - 12, status, canvas.w - 48, TEXT_SMALL,
                      status_bad ? t->destructive : t->fg_dim);
    buttons();
    if (asking)
        wg_dialog_show(&canvas, &dialog);
    ui_present_page(asking ? WG_DIALOG_DIM(dialog.appear) : 0);
    if (!asking) {
        if (is_video())
            video_draw(&canvas, pic_area());
        else
            picture_draw(&canvas, pic_area());
    }
}

static void open_viewer(int i)
{
    const char *why = 0;
    status[0] = '\0';
    connekt_ask();
    picture_close();                            /* the old one goes: the screen shows the spinner while the new one opens */
    video_close();
    viewing = i;
    asking = 0;
    header();
    layout_viewer();
    draw_viewer();
    k86_loading(1);
    if (pics[i].video ? video_open(vol, pics[i].dir, &pics[i].e, &why) : picture_open(vol, pics[i].dir, &pics[i].e, &why)) {
        copy(status, why, sizeof(status));
        status_bad = 1;
    }
    k86_loading(0);
    k86_logf("gallery: open %s", pics[i].e.name);
    header();
    layout_viewer();
    draw_viewer();
}

static void close_viewer(void)
{
    picture_close();
    video_close();
    viewing = -1;
    asking = 0;
    header();
    draw_grid();
}

/* Back: out of the zoom first, then out of the picture. */
static void back_from_viewer(void)
{
    if (viewing >= 0 && !is_video() && picture_zoomed()) {
        picture_zoom_reset();
        draw_viewer();
        return;
    }
    close_viewer();
}

static void step_viewer(int step)
{
    int i = viewing + step;
    if (i < 0 || i >= npics)
        return;
    open_viewer(i);
}

/* --- LiteConnekt: Send to PC (docs/LITECONNEKT-PLAN.md) ------------------------------------------------- */

static int can_send(void)
{
    for (int i = 0; i < connekt.ndevices && i < K86_CONNEKT_DEVICES; i++)
        if (connekt.devices[i].files)
            return 1;
    return 0;
}

/* Ask how things stand; 1 if what the viewer shows has to change. */
static int connekt_ask(void)
{
    char before[sizeof(status)];
    int was_off = b_send.disabled, was_bad = status_bad;
    copy(before, status, sizeof(before));
    memset(&connekt, 0, sizeof(connekt));
    connekt.op = K86_CONNEKT_STATUS;
    if (k86_connekt(&connekt))
        memset(&connekt, 0, sizeof(connekt));
    wg_button_set_disabled(&b_send, !can_send());
    if (sending && connekt.file_serial == sending && !connekt.file_incoming) {
        if (connekt.file_state == K86_CONNEKT_FILE_DONE) {
            sending = 0;
            copy(status, connekt.file_message, sizeof(status));
            status_bad = 0;
            k86_logf("gallery: sent %s", connekt.file_name);
        } else if (connekt.file_state == K86_CONNEKT_FILE_FAILED) {
            sending = 0;
            copy(status, "Not sent. ", sizeof(status));
            append(status, connekt.file_message, sizeof(status));
            status_bad = 1;
            k86_logf("gallery: not sent: %s", connekt.file_message);
        } else if (connekt.file_state == K86_CONNEKT_FILE_SENDING && connekt.file_size) {
            copy(status, "Sending: ", sizeof(status));
            append_number(status, (int)((uint64_t)connekt.file_moved * 100 / connekt.file_size), sizeof(status));
            append(status, "%", sizeof(status));
        }
    }
    return was_off != b_send.disabled || was_bad != status_bad || strcmp(before, status);
}

static void send_picture(void)
{
    if (viewing < 0 || b_send.disabled)
        return;
    static struct k86_connekt c;
    memset(&c, 0, sizeof(c));
    c.op = K86_CONNEKT_SEND;
    c.vol = vol;
    copy(c.folder, pics[viewing].dir, sizeof(c.folder));
    copy(c.file, pics[viewing].e.name, sizeof(c.file));
    k86_loading(1);
    int err = k86_connekt(&c);
    k86_loading(0);
    k86_logf("gallery: send %s (%d)", pics[viewing].e.name, err);
    if (err) {
        sending = 0;
        copy(status, err == -ENODEV ? "No computer can take files now."
                     : err == -EBUSY ? "A file is already on its way."
                     : err == -EFBIG ? "Only files up to 64 MB can be sent."
                     : err == -EACCES ? "That file can't be shared." : "That file couldn't be sent.",
             sizeof(status));
        status_bad = 1;
    } else {
        sending = c.file_serial;
        copy(status, "Sending...", sizeof(status));
        status_bad = 0;
    }
    draw_viewer();
}

static void wallpaper(int where)
{
    const char *why = 0;
    int ok = !picture_wallpaper(where, &why);
    copy(status, ok ? (where == K86_WALLPAPER_LOCK ? "It's on the lock screen now." : "It's the wallpaper now.") : why,
         sizeof(status));
    status_bad = !ok;
    k86_logf("gallery: %s %s", where == K86_WALLPAPER_LOCK ? "lock screen" : "wallpaper", ok ? "set" : "refused");
    draw_viewer();
}

static void delete_now(void)
{
    struct pic *p = &pics[viewing];
    int err = k86_delete(vol, p->dir, p->e.name);
    k86_logf("gallery: delete %s: %s", p->e.name, err ? "refused" : "done");
    asking = 0;
    if (err) {
        copy(status, "It couldn't be deleted.", sizeof(status));
        status_bad = 1;
        draw_viewer();
        return;
    }
    int i = viewing;
    for (int k = i; k < npics - 1; k++) {
        pics[k] = pics[k + 1];             /* its thumbnail's slot goes with it */
    }
    npics--;
    set_scroll(scroll);
    if (!npics) {
        close_viewer();
        return;
    }
    open_viewer(i < npics ? i : npics - 1);     /* the next one (or the one before, at the end) */
}

/* --- input ---------------------------------------------------------------------------------------------- */

/* Is the app's window the one in front? Not when it's minimised or another app is over it. */
static int in_front(void)
{
    struct k86_task tasks[K86_TASKS_MAX];
    struct k86_meminfo mem;
    int n = k86_tasks(tasks, K86_TASKS_MAX, &mem);
    for (int i = 0; i < n && i < K86_TASKS_MAX; i++)
        if (tasks[i].flags & K86_TASK_SELF)
            return (tasks[i].flags & K86_TASK_FRONT) != 0;
    return 1;
}

static void timer(void)
{
    int busy = 0, changed = 0;
    static int was_busy;
    uint32_t now = k86_uptime_ms();
    if (is_video()) {
        static uint32_t looked;
        if ((video_playing() || video_audio_held()) && now - looked >= 500) {
            looked = now;
            if (!in_front())
                video_pause();              /* not in front: no sound or decoding behind another app */
        }
        if (video_tick() && !asking)
            video_draw(&canvas, pic_area());
    }
    if (viewing >= 0 && pinching && !pinch_update())
        pinch_end();                        /* the fingers left without another pointer event */
    if (viewing >= 0 && !pinching && connekt_ask())
        draw_viewer();                      /* Send to PC came or went, or how it is going */
    if (viewing < 0 && now - last_poll >= POLL_MS - 100) {   /* a picture taken or deleted elsewhere (Camera) */
        last_poll = now;
        if (folders_signature() != pic_sig) {
            scan();
            set_scroll(scroll);
            changed = 1;
        }
    }
    if (viewing < 0 && fling && !dragging) {    /* the fling slows down, then stops */
        set_scroll(scroll - fling * TICK_MS / 256);
        fling = fling * 94 / 100;
        if (fling > -FLING_MIN && fling < FLING_MIN)
            fling = 0;
        if (scroll == 0 || scroll == max_scroll())
            fling = 0;                      /* at an end */
        busy = 1;
    }
    if (viewing < 0 && thumb_step())
        busy = 1;
    if (viewing < 0 && (busy || was_busy || changed))
        draw_grid();
    was_busy = busy;
    k86_timer_set(busy || fling || pinching || video_playing() ? TICK_MS : sending ? 500 : POLL_MS);
}

static void grid_pointer(const struct wg_pointer *p, uint32_t ms)
{
    if (p->down) {
        press_x = p->x;
        press_y = last_y = p->y;
        last_ms = ms;
        scroll0 = scroll;
        dragging = 0;
        fling = 0;
        pressed = tile_at(p->x, p->y);
        draw_grid();
        return;
    }
    if (p->held) {
        if (!dragging && (p->y - press_y > SLOP || press_y - p->y > SLOP)) {
            dragging = 1;
            pressed = -1;
        }
        if (dragging) {
            uint32_t dt = ms - last_ms;
            if (dt > 0) {                   /* the finger's speed, for a fling */
                int32_t v = (int32_t)((p->y - last_y) * 256 / (int)dt);
                fling = (fling + v) / 2;
            }
            last_ms = ms;
            last_y = p->y;
            set_scroll(scroll0 - (p->y - press_y));
            draw_grid();
        }
        return;
    }
    if (!p->up)
        return;
    int was = pressed;
    pressed = -1;
    if (dragging) {
        dragging = 0;
        if (ms - last_ms > 80)
            fling = 0;                      /* it stopped before it let go: no fling */
        if (fling)
            k86_timer_set(TICK_MS);
        draw_grid();
        return;
    }
    if (was >= 0 && was == tile_at(p->x, p->y))
        open_viewer(was);
    else
        draw_grid();
}

/* --- zoom: two fingers spread or pinch the picture, one finger drags it when it's zoomed ------------------ */

static struct gfx_rect pic_area(void)
{
    return (struct gfx_rect){ 0, UI_BAR_H, canvas.w, b_send.r.y - UI_BAR_H - text_height(TEXT_SMALL) - 24 };
}

static int off_x, off_y, have_off;      /* screen pixels minus canvas pixels (from the pointer's own finger) */
static int32_t pz_s0, pz_cx0, pz_cy0;   /* the view when the pinch began (16.16) */
static int pz_d0, pz_mx0, pz_my0;       /* the fingers' distance and middle then (canvas pixels) */
static int panning, pan_x, pan_y;
static int32_t pan_cx, pan_cy;

static int isqrt(int64_t v)
{
    int64_t r = 0, b = 1LL << 40;
    while (b > v)
        b >>= 2;
    for (; b; b >>= 2) {
        if (v >= r + b) {
            v -= r + b;
            r = (r >> 1) + b;
        } else {
            r >>= 1;
        }
    }
    return (int)r;
}

static void zoom_show(int fast)
{
    picture_draw(&canvas, pic_area());
    (void)fast;
}

/* The fingers now: 1 if two are down (the pinch carries on). */
static int pinch_update(void)
{
    struct k86_touch2 t;
    struct gfx_rect a = pic_area();
    int info_h = text_height(TEXT_SMALL) + 12;
    int aw = a.w, ah = a.h - info_h;
    if (!have_off || !k86_touch2(&t) || t.n < 2)
        return 0;
    int mx = (t.x1 + t.x2) / 2 - off_x, my = (t.y1 + t.y2) / 2 - off_y;
    int d = isqrt((int64_t)(t.x2 - t.x1) * (t.x2 - t.x1) + (int64_t)(t.y2 - t.y1) * (t.y2 - t.y1));
    int32_t fit, s, cx, cy;
    if (!pinching) {
        pinching = 1;
        dragging = 0;
        panning = 0;
        pz_d0 = d < 8 ? 8 : d;
        pz_mx0 = mx;
        pz_my0 = my;
        picture_zoom_get(a, &fit, &pz_s0, &pz_cx0, &pz_cy0);
        k86_timer_set(TICK_MS);             /* the fingers are watched every tick, too */
        return 1;
    }
    int32_t s0 = pz_s0;
    picture_zoom_get(a, &fit, &s, &cx, &cy);
    int64_t ns = (int64_t)s0 * d / pz_d0;
    if (ns < fit)
        ns = fit;
    if (ns > (int64_t)0x7fffffff / 2)
        ns = 0x7fffffff / 2;
    /* The picture point that was under the fingers' middle stays under it. */
    int64_t vcx = a.x + aw / 2, vcy = a.y + ah / 2;
    int64_t px = pz_cx0 + (((int64_t)(pz_mx0 - vcx) << 16) << 16) / pz_s0;
    int64_t py = pz_cy0 + (((int64_t)(pz_my0 - vcy) << 16) << 16) / pz_s0;
    int64_t ncx = px - (((int64_t)(mx - vcx) << 16) << 16) / ns;
    int64_t ncy = py - (((int64_t)(my - vcy) << 16) << 16) / ns;
    picture_zoom_set(a, (int32_t)ns, (int32_t)ncx, (int32_t)ncy, 1);
    zoom_show(1);
    return 1;
}

static void pinch_end(void)
{
    struct gfx_rect a = pic_area();
    int32_t fit, s, cx, cy;
    pinching = 0;
    panning = 0;
    picture_zoom_get(a, &fit, &s, &cx, &cy);
    picture_zoom_set(a, s, cx, cy, 0);      /* drawn properly now */
    zoom_show(0);
    k86_timer_set(POLL_MS);
}

/* A pointer event in the viewer, before the buttons: 1 if the zoom took it. */
static int zoom_pointer(const struct wg_pointer *p)
{
    struct k86_touch2 t;
    struct gfx_rect a = pic_area();
    if (p->held || p->down) {
        if (k86_touch2(&t) && t.n >= 1) {
            off_x = t.x1 - p->x;
            off_y = t.y1 - p->y;
            have_off = 1;
        }
    }
    if (pinch_update())
        return 1;
    if (pinching) {                         /* fewer than two fingers now: the pinch is over */
        pinch_end();
        return 1;
    }
    if (picture_zoomed()) {                 /* zoomed: one finger drags the picture */
        if (p->down && p->y >= a.y && p->y < a.y + a.h) {
            int32_t fit;
            panning = 1;
            pan_x = p->x;
            pan_y = p->y;
            picture_zoom_get(a, &fit, &pz_s0, &pan_cx, &pan_cy);
            return 1;
        }
        if (panning && p->held) {
            int32_t fit, s, cx, cy;
            picture_zoom_get(a, &fit, &s, &cx, &cy);
            int64_t ncx = pan_cx - (((int64_t)(p->x - pan_x) << 16) << 16) / s;
            int64_t ncy = pan_cy - (((int64_t)(p->y - pan_y) << 16) << 16) / s;
            picture_zoom_set(a, s, (int32_t)ncx, (int32_t)ncy, 1);
            zoom_show(1);
            return 1;
        }
        if (panning && p->up) {
            panning = 0;
            pinch_end();
            return 1;
        }
    }
    return 0;
}

static void viewer_pointer(const struct wg_pointer *p)
{
    if (!asking && !is_video() && zoom_pointer(p))
        return;
    if (asking) {
        int r = wg_dialog_pointer(&dialog, p);
        if (r == 0) {
            asking = 0;
            draw_viewer();
        } else if (r > 0) {
            delete_now();
        } else if (dialog.dirty) {
            wg_dialog_draw(&canvas, &dialog);
            k86_present(dialog.r.x, dialog.r.y, dialog.r.w, dialog.r.h);
        }
        return;
    }
    if (wg_button_pointer(&b_send, p)) {
        send_picture();
        return;
    }
    if (!is_video() && wg_button_pointer(&b_lock, p)) {
        wallpaper(K86_WALLPAPER_LOCK);
        return;
    }
    if (!is_video() && wg_button_pointer(&b_wall, p)) {
        wallpaper(K86_WALLPAPER_DESKTOP);
        return;
    }
    if (wg_button_pointer(&b_delete, p)) {
        asking = 1;
        wg_dialog_init(&dialog, is_video() ? "Delete this video?" : "Delete this picture?", "It will be gone for good.",
                       "Delete", WG_BUTTON_DESTRUCTIVE, 0);
        layout_viewer();
        dialog.appear = 0;                  /* it fades in, the card rising */
        wg_animate(&dialog.appear, 0, 256, 180, draw_viewer, k86_uptime_ms);
        return;
    }
    if (b_send.dirty || b_lock.dirty || b_wall.dirty || b_delete.dirty) {
        buttons();
        k86_present(0, b_send.r.y, canvas.w, canvas.h - b_send.r.y);
    }
    if (p->down && p->y >= UI_BAR_H && p->y < b_send.r.y - 12) {
        press_x = p->x;
        dragging = 1;
    } else if (p->up && dragging) {
        dragging = 0;
        int dx = p->x - press_x;
        if (dx < -SWIPE || dx > SWIPE)
            step_viewer(dx < 0 ? 1 : -1);   /* a swipe left: the next one */
        else if (is_video() && dx > -SLOP && dx < SLOP && p->y < b_send.r.y - 12) {
            video_tap(pic_area(), p->x, p->y);    /* a tap: play or pause, or seek on the bar */
            video_draw(&canvas, pic_area());
        }
    }
}

static void key(const struct key_event *k)
{
    if (!k->pressed)
        return;
    if (asking) {
        int r = wg_dialog_key(&dialog, k);
        if (r == 0) {
            asking = 0;
            draw_viewer();
        } else if (r > 0) {
            delete_now();
        }
        return;
    }
    if (viewing >= 0) {
        if (k->key == KEY_ESC)
            back_from_viewer();             /* the phone's Back */
        else if (k->key == KEY_RIGHT)
            step_viewer(1);
        else if (k->key == KEY_LEFT)
            step_viewer(-1);
        return;
    }
    if (k->key == KEY_DOWN || k->key == KEY_UP) {
        set_scroll(scroll + (k->key == KEY_DOWN ? 1 : -1) * (tile() + GAP));
        draw_grid();
    }
}

int main(void)
{
    if (k86_window_open(&win))
        return 1;
    canvas = (struct gfx_surface){ win.canvas, win.w, win.h, win.stride };
    k86_window_bare(1);                         /* no header bar: it draws its own (sdk/ui.h) */
    ui_bind(&canvas);
    picture_app = "gallery";
    b_send = (struct wg_button){ .label = "Send to PC" };
    b_lock = (struct wg_button){ .label = "Lock Screen" };
    b_wall = (struct wg_button){ .label = "Wallpaper", .style = WG_BUTTON_SUGGESTED };
    b_delete = (struct wg_button){ .label = "Delete", .style = WG_BUTTON_DESTRUCTIVE };
    vol = k86_home(home);
    scan();
    header();
    draw_grid();
    k86_timer_set(TICK_MS);                /* the thumbnails in the background, then a look for new pictures now and then */
    k86_log("gallery: open");
    for (;;) {
        struct k86_event ev;
        k86_back_wanted(viewing >= 0);
        if (k86_wait_event(&ev))
            return 1;
        switch (ev.type) {
        case K86_EVENT_POINTER: {
            struct wg_pointer p = wg_pointer_make(ev.x, ev.y, ev.buttons, ev.changed, ev.time_ms);
            enum ui_tapped tapped;
            if (viewing >= 0 && !asking && !pinching && ui_bar_pointer(&ev, &tapped)) {
                if (tapped == UI_TAPPED_BACK)
                    back_from_viewer();
            } else if (viewing >= 0)
                viewer_pointer(&p);
            else
                grid_pointer(&p, ev.time_ms);
            break;
        }
        case K86_EVENT_SCROLL:
            if (viewing < 0) {
                set_scroll(scroll + ev.id * (tile() + GAP));
                draw_grid();
            }
            break;
        case K86_EVENT_KEY:     key(&ev.key); break;
        case K86_EVENT_TIMER:   timer(); break;
        case K86_EVENT_HEADER:
            if (ev.id == BACK_ID)
                back_from_viewer();
            break;
        case K86_EVENT_THEME:
            if (viewing >= 0)
                draw_viewer();
            else
                draw_grid();
            break;
        case K86_EVENT_RESIZE:
            canvas.w = ev.x;
            canvas.h = ev.y;
            ui_bind(&canvas);
            set_scroll(scroll);
            if (viewing >= 0) {
                layout_viewer();
                draw_viewer();
            } else {
                draw_grid();
            }
            break;
        case K86_EVENT_CLOSE:   return 0;
        default:                break;
        }
    }
}

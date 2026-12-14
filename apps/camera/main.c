/* LiteKern Go: Camera. A live picture from the rear camera (or the front one: the button at the top right
 * switches), and a button that
 * saves a 720x1280 photo to Pictures/Camera, where Gallery shows it, and a little
 * picture of the last photo that opens Gallery. Exposure and white balance follow
 * the scene by themselves; focus is found on opening, and with a tap wherever you want
 * it sharp.
 *
 * Logged ("user: camera: ...") for the tests. */
#include "cam.h"
#include "kernel/text.h"
#include "kernel/theme.h"
#include "kernel/widget.h"
#include "sdk/kern86.h"
#include "sdk/ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FRAME_MS 16
#define EXPOSE_EVERY 6                  /* frames: a change takes a couple to show */
#define BALANCE_EVERY 8
#define BUTTON_R 72
#define BUTTON_BELOW 150                /* its centre, up from the bottom */
#define NOTE_MS 2000
#define ZOOM_R 32                       /* the zoom buttons' radius, and where they sit: above the shutter */
#define ZOOM_STEP 104
#define NZOOMS 3
#define SWITCH_R 38                     /* the front/back button, top right */
#define PILL_W 104                      /* the Photo / Video switch, top middle: each half's width and the height */
#define PILL_H 64
#define RED 0xe53935
#define BACK_R 36                       /* the back button, top left */
#define STRIP_H 316                     /* the dimmed strip along the bottom: Photo / Video and the shutter */

static struct k86_window win;
static struct gfx_surface canvas;
static int have_camera, shoot, busy;
/* Video's two kinds. Smooth: the picture is drawn at SMOOTH_W wide and shown enlarged, for near 30 a second.
 * Quality: drawn at the screen's size and shrunk to 576 x 1024, sharper and about half as many. */
#define SMOOTH_W 432
static int quality;
static uint32_t *small_pic;             /* the picture while recording Smooth */
static int small_h;                     /* 0: not recording Smooth */
static int zoom = 1;                    /* 1, 2 or 3 */
static struct photo_job *job;           /* a photo being made in the background */
static uint32_t job_began;
static int red = 310, blue = 640;       /* a guess until the first frame */
static char note[80];
static uint32_t note_until;
static uint32_t frames;
static uint32_t thumb[THUMB * THUMB];
static int have_thumb;
static int focus_pending = 1;
static int focus_x, focus_y;            /* on screen, for the square */
/* A tap on the picture focuses there, and shows a brightness slider beside the square for a while. */
#define AIM_MS 4000
#define SLIDE_HALF 120                  /* the slider's line, each way from the middle */
#define SLIDE_DRAG 320                  /* px of finger for the whole way from the middle: gentle */
#define YELLOW 0xffd60a
static uint32_t aim_until;              /* the slider shows until then */
static int bright, sliding, slide_y, slide_from;
static int video_mode;                  /* the shutter records instead of taking a photo */
static int leave;                       /* the back button: close */

static int strip_y(void);

static int zoom_cx(int i)
{
    return canvas.w / 2 + (i - 1) * ZOOM_STEP;
}

static int zoom_cy(void)
{
    return strip_y() - ZOOM_R - 20;
}

static int switch_cx(void)              /* right of the shutter, as the last picture is left of it */
{
    return canvas.w - 56 - THUMB / 2;
}

static int switch_cy(void)
{
    return canvas.h - BUTTON_BELOW;
}

static int back_cx(void)
{
    return 24 + BACK_R;
}

static int top_cy(void)                 /* the back button's line */
{
    return 24 + BACK_R;
}

static int strip_y(void)
{
    return canvas.h - STRIP_H;
}

/* Two arrows chasing each other: the other camera. */
static void switch_draw(void)
{
    int cx = switch_cx(), cy = switch_cy();
    gfx_fill_circle(&canvas, cx, cy, SWITCH_R, 0x303030);
    gfx_thick_line(&canvas, cx - 16, cy - 9, cx + 14, cy - 9, 3, 0xffffff);
    gfx_thick_line(&canvas, cx + 14, cy - 9, cx + 6, cy - 17, 3, 0xffffff);
    gfx_thick_line(&canvas, cx + 14, cy - 9, cx + 6, cy - 1, 3, 0xffffff);
    gfx_thick_line(&canvas, cx + 16, cy + 9, cx - 14, cy + 9, 3, 0xffffff);
    gfx_thick_line(&canvas, cx - 14, cy + 9, cx - 6, cy + 1, 3, 0xffffff);
    gfx_thick_line(&canvas, cx - 14, cy + 9, cx - 6, cy + 17, 3, 0xffffff);
}

static int pill_x(void)
{
    return canvas.w / 2 - PILL_W;
}

static int pill_y(void)                 /* Photo / Video: above the shutter */
{
    return canvas.h - BUTTON_BELOW - BUTTON_R - 56 - PILL_H / 2;
}

/* The switches' symbols, centred on x, y: a camera, a camcorder, a bolt (smooth), a sparkle (quality). */
enum { SYM_PHOTO, SYM_VIDEO, SYM_SMOOTH, SYM_QUALITY };

static void symbol(int which, int x, int y, uint32_t c, uint32_t back)
{
    if (which == SYM_PHOTO) {
        gfx_fill_round_rect(&canvas, x - 10, y - 17, 20, 10, 4, c);
        gfx_fill_round_rect(&canvas, x - 22, y - 11, 44, 30, 7, c);
        ui_disc(&canvas, x, y + 4, 10, back);
        ui_disc(&canvas, x, y + 4, 5, c);
    } else if (which == SYM_VIDEO) {
        gfx_fill_round_rect(&canvas, x - 23, y - 14, 32, 28, 7, c);
        for (int i = 0; i < 12; i++)                    /* the lens: a wedge */
            gfx_fill_rect(&canvas, x + 12 + i, y - 5 - i * 3 / 4, 1, 10 + i * 3 / 2, c);
    } else if (which == SYM_SMOOTH) {
        for (int i = 0; i <= 22; i++)                   /* the bolt's two blades */
            gfx_fill_rect(&canvas, x + 7 - i * 18 / 22, y - 22 + i, 3 + i * 9 / 22, 1, c);
        for (int i = 0; i <= 22; i++)
            gfx_fill_rect(&canvas, x - 5 + i * 1 / 22 - 1, y - 2 + i, 15 - i * 14 / 22, 1, c);
    } else {
        for (int i = -20; i <= 20; i++) {               /* four points, the sides curved in */
            int d = 20 - (i < 0 ? -i : i), w = d * d / 20;
            gfx_fill_rect(&canvas, x - w, y + i, 2 * w + 1, 1, c);
        }
        gfx_fill_rect(&canvas, x - 20, y - 1, 41, 3, c);
    }
}

/* A pill of two symbols, the one chosen lit. */
static void switch_pill(int x, int y, int left, int on)
{
    gfx_fill_round_rect(&canvas, x, y, PILL_W * 2, PILL_H, PILL_H / 2, 0x202020);
    for (int i = 0; i < 2; i++) {
        int px = x + i * PILL_W;
        uint32_t back = i == on ? 0xffffff : 0x202020;
        if (i == on)
            gfx_fill_round_rect(&canvas, px + 4, y + 4, PILL_W - 8, PILL_H - 8, (PILL_H - 8) / 2, back);
        symbol(left + i, px + PILL_W / 2, y + PILL_H / 2, i == on ? 0x202020 : 0xffffff, back);
    }
}

/* Photo and Video, the one in use lit; while recording, the time in its place. */
static void pill_draw(void)
{
    if (rec_active()) {
        uint32_t s = rec_ms() / 1000;
        char t[16];
        snprintf(t, sizeof(t), "%u:%02u", s / 60, s % 60);
        int w = text_width(t, TEXT_BOLD) + 80, x = (canvas.w - w) / 2;
        gfx_fill_round_rect(&canvas, x, pill_y(), w, PILL_H, PILL_H / 2, 0x202020);
        if ((k86_uptime_ms() / 500) % 2 == 0)
            gfx_fill_circle(&canvas, x + 32, pill_y() + PILL_H / 2, 10, RED);
        text_draw(&canvas, x + 56, pill_y() + (PILL_H - text_height(TEXT_BOLD)) / 2, t, TEXT_BOLD, 0xffffff);
        return;
    }
    switch_pill(pill_x(), pill_y(), SYM_PHOTO, video_mode != 0);
}

/* Top right, in Video: Smooth / Quality. */
static int kind_x(void)
{
    return canvas.w - 24 - PILL_W * 2;
}

static int kind_y(void)
{
    return top_cy() - PILL_H / 2;
}

static void kind_draw(void)
{
    if (video_mode && !rec_active())
        switch_pill(kind_x(), kind_y(), SYM_SMOOTH, quality);
}

static int start_recording(void)
{
    if (quality)
        return rec_start(576, 1024);
    int h = (int)((int64_t)SMOOTH_W * canvas.h / canvas.w) & ~15;    /* the screen's shape, whole JPEG blocks */
    small_pic = malloc((size_t)SMOOTH_W * (size_t)h * 4);
    if (!small_pic || rec_start(SMOOTH_W, h)) {
        free(small_pic);
        small_pic = 0;
        return -1;
    }
    small_h = h;
    return 0;
}

static int thumb_x(void)
{
    return 56;
}

static int thumb_y(void)
{
    return canvas.h - BUTTON_BELOW - THUMB / 2;
}

static void button_draw(int pressed)
{
    int cx = canvas.w / 2, cy = canvas.h - BUTTON_BELOW;
    gfx_fill_circle(&canvas, cx, cy, BUTTON_R, 0xffffff);
    gfx_fill_circle(&canvas, cx, cy, BUTTON_R - 10, 0x202020);
    if (!video_mode)
        gfx_fill_circle(&canvas, cx, cy, BUTTON_R - 18, pressed ? 0xc0c0c0 : 0xffffff);
    else if (rec_active())
        gfx_fill_round_rect(&canvas, cx - 26, cy - 26, 52, 52, 10, RED);        /* stop */
    else
        gfx_fill_circle(&canvas, cx, cy, BUTTON_R - 18, RED);
}

static void zoom_draw(void)
{
    for (int i = 0; i < NZOOMS; i++) {
        int on = zoom == i + 1;
        char label[4] = { (char)('1' + i), 'x', 0, 0 };
        gfx_fill_circle(&canvas, zoom_cx(i), zoom_cy(), ZOOM_R, on ? 0xffffff : 0x303030);
        text_draw(&canvas, zoom_cx(i) - text_width(label, TEXT_BOLD) / 2, zoom_cy() - text_height(TEXT_BOLD) / 2, label,
                  TEXT_BOLD, on ? 0x202020 : 0xffffff);
    }
}

static void back_draw(void)
{
    int cx = back_cx(), cy = top_cy();
    ui_disc(&canvas, cx, cy, BACK_R, 0x202020);
    gfx_thick_line(&canvas, cx + 5, cy - 12, cx - 7, cy, 5, 0xffffff);
    gfx_thick_line(&canvas, cx - 7, cy, cx + 5, cy + 12, 5, 0xffffff);
}

/* The strip's dimming: once on each fresh picture, before anything is drawn on it. */
static void shade(void)
{
    gfx_darken(&canvas, 0, strip_y(), canvas.w, STRIP_H, 150);
}

static int slider_x(void)               /* right of the square, or left of it near the edge */
{
    return focus_x + 116 < canvas.w - 30 ? focus_x + 116 : focus_x - 116;
}

static int slider_y(void)               /* its middle: with the square, but all of it on the picture */
{
    int low = SLIDE_HALF + 30, high = strip_y() - SLIDE_HALF - 30;
    return focus_y < low ? low : focus_y > high ? high : focus_y;
}

/* A line with a little sun on it: up is brighter. */
static void slider_draw(void)
{
    int x = slider_x(), mid = slider_y(), y = mid - bright * SLIDE_HALF / 100;
    if (y - 30 > mid - SLIDE_HALF)
        gfx_fill_rect(&canvas, x - 1, mid - SLIDE_HALF, 3, y - 30 - (mid - SLIDE_HALF), YELLOW);
    if (mid + SLIDE_HALF > y + 30)
        gfx_fill_rect(&canvas, x - 1, y + 30, 3, mid + SLIDE_HALF - y - 30, YELLOW);
    ui_disc(&canvas, x, y, 11, YELLOW);
    static const int ray[8][2] = { { 10, 0 }, { 7, 7 }, { 0, 10 }, { -7, 7 }, { -10, 0 }, { -7, -7 }, { 0, -10 }, { 7, -7 } };
    for (int i = 0; i < 8; i++)
        gfx_thick_line(&canvas, x + ray[i][0] * 17 / 10, y + ray[i][1] * 17 / 10, x + ray[i][0] * 23 / 10,
                       y + ray[i][1] * 23 / 10, 3, YELLOW);
}

/* 1 if the finger is the slider's. */
static int slider_pointer(const struct wg_pointer *p)
{
    if (p->down && k86_uptime_ms() < aim_until) {
        int dx = p->x - slider_x(), dy = p->y - slider_y();
        if (dx > -45 && dx < 45 && dy > -SLIDE_HALF - 40 && dy < SLIDE_HALF + 40) {
            sliding = 1;
            slide_y = p->y;
            slide_from = bright;
        }
    }
    if (!sliding)
        return 0;
    int to = slide_from + (slide_y - p->y) * 100 / SLIDE_DRAG;
    to = to > 100 ? 100 : to < -100 ? -100 : to;
    if (to != bright) {
        bright = to;
        cam_bias(bright);
    }
    aim_until = k86_uptime_ms() + AIM_MS;
    if (p->up) {
        sliding = 0;
        k86_logf("camera: brightness %d", bright);
    }
    return 1;
}

/* A new spot, or the other camera: back to what auto-exposure picks. */
static void bright_reset(void)
{
    bright = 0;
    sliding = 0;
    cam_bias(0);
}

static void overlay(void)
{
    back_draw();
    button_draw(busy);
    zoom_draw();
    if (!rec_active())
        switch_draw();
    pill_draw();
    kind_draw();
    if (have_thumb) {
        struct gfx_surface t = { thumb, THUMB, THUMB, THUMB };
        struct gfx_rect frame = { thumb_x() - 3, thumb_y() - 3, THUMB + 6, THUMB + 6 };
        gfx_fill_round_rect(&canvas, frame.x, frame.y, frame.w, frame.h, 19, 0xffffff);
        gfx_blit(&canvas, thumb_x(), thumb_y(), &t, 0, 0, THUMB, THUMB);
        ui_round_corners(&canvas, (struct gfx_rect){ thumb_x(), thumb_y(), THUMB, THUMB }, 16, 0xffffff);
    }
    int aiming = sliding || k86_uptime_ms() < aim_until;
    if (focus_active() || aiming) {
        int s = 70;
        uint32_t c = aiming ? YELLOW : 0xffffff;
        gfx_rect_outline(&canvas, focus_x - s, focus_y - s, s * 2, s * 2, c);
        gfx_rect_outline(&canvas, focus_x - s + 1, focus_y - s + 1, s * 2 - 2, s * 2 - 2, c);
    }
    if (aiming)
        slider_draw();
    if (note[0] && k86_uptime_ms() < note_until) {
        int w = text_width(note, TEXT_BODY) + 48, x = (canvas.w - w) / 2;
        gfx_fill_round_rect(&canvas, x, 120, w, 64, 32, 0x202020);
        text_draw(&canvas, x + 24, 120 + (64 - text_height(TEXT_BODY)) / 2, note, TEXT_BODY, 0xffffff);
    }
}

static void say(const char *text)
{
    snprintf(note, sizeof(note), "%s", text);
    note_until = k86_uptime_ms() + NOTE_MS;
}

static void draw_message(const char *text)
{
    const struct theme *t = theme_get();
    gfx_fill_rect(&canvas, 0, 0, canvas.w, canvas.h, t->window_bg);
    text_draw(&canvas, (canvas.w - text_width(text, TEXT_BODY)) / 2, 420, text, TEXT_BODY, t->fg_dim);
    k86_present(0, 0, canvas.w, canvas.h);
}

/* Focus on a point of the screen. The preview's a quarter turn from the sensor,
 * 2 screen pixels to a Bayer cell of 2 sensor pixels, so 1 to 1 once turned. */
static void focus_on(int x, int y)
{
    int sx, sy;
    if (cam_front())
        return;                                 /* no lens motor in the front camera */
    photo_screen_to_sensor(x, y, &sx, &sy);
    focus_x = x;
    focus_y = y;
    focus_at(sx, sy);
}

static int restreamed;                  /* take() restarted the stream: the frame in hand is gone */

/* A photo that's been made in the background: saved here (the shell is spoken to from this thread
 * only), and the note and the thumbnail updated. */
static void job_finish(void)
{
    char name[64];
    int err = photo_encode_finish(job, name);
    job = 0;
    busy = 0;
    if (err) {
        k86_log("camera: couldn't save the photo");
        say("Couldn't save the photo");
    } else {
        k86_logf("camera: saved %s in %u ms from the shutter", name, k86_uptime_ms() - job_began);
        say("Saved to Gallery");
        have_thumb = photo_thumb(thumb);
    }
}

/* The photo: the sensor goes to its photo mode for one frame (cam_still); the live picture is
 * back at once and the frame is turned into a PNG in the background. If the photo mode doesn't
 * come up, the live frame in hand is used as it is. */
static void take(const uint8_t *frame)
{
    int w = 0, h = 0, rb = 0;
    shoot = 0;
    if (job)
        return;                                 /* the last one's still being made */
    busy = 1;
    say("Saving" TEXT_ELLIPSIS);
    note_until = k86_uptime_ms() + 60000;       /* until it's done */
    overlay();
    k86_present(0, 0, canvas.w, canvas.h);
    job_began = k86_uptime_ms();
    size_t live_len = (size_t)cam_stride() * CAM_H;
    uint8_t *live = malloc(live_len);           /* the live frame goes when the stream restarts */
    if (live)
        memcpy(live, frame, live_len);
    int live_stride = cam_stride();
    uint8_t *still = cam_still(&w, &h, &rb, cam_front() ? 0 : focus_restore);
    restreamed = 1;
    if (!cam_front())
        focus_restore();                        /* the lens lost its power again */
    k86_logf("camera: the frame took %u ms (%s)", k86_uptime_ms() - job_began, still ? "photo mode" : "live frame");
    if (still) {
        free(live);
        k86_logf("camera: making a photo from %dx%d, zoom %d", (uint32_t)w, (uint32_t)h, (uint32_t)zoom);
        job = photo_encode_start(still, w, h, rb, red, blue, zoom);
    } else if (live) {
        job = photo_encode_start(live, CAM_W, CAM_H, live_stride, red, blue, zoom);
    }
    if (!job) {
        busy = 0;
        say("Couldn't save the photo");
    }
}

/* End the recording and save it (the file is written whole, which takes a moment: the note says so first). */
static void stop_recording(void)
{
    int smooth = small_h;
    char name[64];
    say("Saving" TEXT_ELLIPSIS);
    note_until = k86_uptime_ms() + 60000;
    overlay();
    k86_present(0, 0, canvas.w, canvas.h);
    uint32_t began = k86_uptime_ms();
    int err = rec_stop(name);
    if (smooth) {
        free(small_pic);
        small_pic = 0;
        small_h = 0;
    }
    if (err) {
        k86_log("camera: couldn't save the video");
        say("Couldn't save the video");
    } else {
        k86_logf("camera: saved %s in %u ms", name, k86_uptime_ms() - began);
        say("Saved to Gallery");
        have_thumb = photo_thumb(thumb);
    }
}

static void timer(void)
{
    int slot, got = -1;
    const uint8_t *frame = 0, *newest;
    while ((newest = cam_next(&slot))) {        /* behind: only the newest matters */
        if (got >= 0)
            cam_release(got);
        got = slot;
        frame = newest;
    }
    if (got < 0)
        return;
    frames++;
    if (job && photo_encode_done(job))
        job_finish();
    if (focus_pending && frames > 12) {         /* the exposure's settled by then */
        focus_pending = 0;
        focus_on(canvas.w / 2, canvas.h / 2);
    }
    focus_frame(frame);
    if (frames % EXPOSE_EVERY == 0 && !focus_active())
        cam_expose(frame);
    if (frames % BALANCE_EVERY == 1)
        photo_balance(frame, &red, &blue);
    static uint32_t since, work, skipped;
    uint32_t t0 = k86_uptime_ms();
    int draw = !job || frames % 3 == 0 || rec_active();          /* while a photo is made, the live picture takes a third of the CPU */
    photo_zoom_set(zoom);
    static uint32_t made, pictures;                 /* while recording: where the time goes, for the log */
    if (rec_active() && small_h) {                  /* Smooth: drawn at the video's size, shown enlarged */
        photo_preview_sized(frame, red, blue, small_pic, SMOOTH_W, small_h, SMOOTH_W, canvas.w, canvas.h);
        rec_frame(small_pic, SMOOTH_W, small_h, SMOOTH_W);
        struct gfx_surface src = { small_pic, SMOOTH_W, small_h, SMOOTH_W };
        gfx_blit_scaled(&canvas, (struct gfx_rect){ 0, 0, canvas.w, canvas.h }, &src,
                        (struct gfx_rect){ 0, 0, SMOOTH_W, small_h }, 255, 0);
        shade();
    } else if (draw) {
        photo_preview(frame, red, blue, canvas.px, canvas.w, canvas.h, canvas.stride);
        if (rec_active())
            rec_frame(canvas.px, canvas.w, canvas.h, canvas.stride);   /* before the buttons are drawn over it */
        shade();
    }
    if (rec_active()) {
        made += k86_uptime_ms() - t0;
        if (++pictures == 60) {
            k86_logf("camera: recording: %u ms to draw each picture", made / 60);
            made = pictures = 0;
        }
        if (rec_full() || rec_ms() >= 180000u)
            stop_recording();
    }
    if (shoot)
        take(frame);
    if (draw) {
        overlay();
        k86_present(0, 0, canvas.w, canvas.h);
    }
    if (restreamed)
        restreamed = 0;                         /* a new stream: its buffers are all queued already */
    else
        cam_release(got);
    work += k86_uptime_ms() - t0;
    if (!since)
        since = t0;
    if (frames % 60 == 0) {                     /* how fast it's going, for the log */
        uint32_t span = k86_uptime_ms() - since;
        k86_logf("camera: %u frames shown in %u ms, %u ms of work each", 60u, span, work / 60);
        since = k86_uptime_ms();
        work = 0;
    }
    (void)skipped;
}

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

/* The timer: twice a second look whether the app is in front; if not, the sensor is stopped (it was using a
 * whole core of the CPU in the background) and it comes back when the app does. */
static void timer_event(void)
{
    static uint32_t checked;
    static int paused;
    uint32_t now = k86_uptime_ms();
    if (now - checked >= 500) {
        checked = now;
        int front = in_front();
        if (!front && rec_active())
            stop_recording();                   /* leaving the app ends it: the file is kept */
        if (!front && !paused && !job && !shoot) {
            cam_pause();
            paused = 1;
            k86_timer_set(500);
            k86_log("camera: not in front, the live picture is paused");
        } else if (front && paused) {
            if (cam_resume())
                k86_log("camera: the live picture didn't come back");
            if (!cam_front())
                focus_restore();
            paused = 0;
            k86_timer_set(FRAME_MS);
            k86_log("camera: in front again");
        }
    }
    if (!paused)
        timer();
}

/* The button: the other camera. The live picture stops for a moment while it comes up. */
static void switch_camera(void)
{
    if (job || busy || rec_active())
        return;
    bright_reset();
    aim_until = 0;
    int err = cam_switch();
    frames = 0;                                 /* (no frame in hand, so no "restreamed": that would lose a buffer) */
    focus_pending = !cam_front();               /* the front has no lens to focus */
    if (err) {
        say("That camera won't start");
    } else {
        say(cam_front() ? "Front camera" : "Rear camera");
        k86_logf("camera: the %s camera", cam_front() ? "front" : "rear");
    }
}

static void pointer(const struct k86_event *ev)
{
    struct wg_pointer p = wg_pointer_make(ev->x, ev->y, ev->buttons, ev->changed, ev->time_ms);
    int dx = p.x - canvas.w / 2, dy = p.y - (canvas.h - BUTTON_BELOW);
    if (have_camera && slider_pointer(&p))
        return;
    if (!p.up)
        return;
    {
        int bx = p.x - back_cx(), by = p.y - top_cy();
        if (bx * bx + by * by < (BACK_R + 20) * (BACK_R + 20)) {
            leave = 1;
            return;
        }
    }
    if (!have_camera)
        return;
    {
        int sx = p.x - switch_cx(), sy = p.y - switch_cy();
        if (sx * sx + sy * sy < (SWITCH_R + 16) * (SWITCH_R + 16)) {
            switch_camera();
            return;
        }
    }
    for (int i = 0; i < NZOOMS; i++) {
        int zx = p.x - zoom_cx(i), zy = p.y - zoom_cy();
        if (zx * zx + zy * zy < (ZOOM_R + 14) * (ZOOM_R + 14)) {
            if (zoom != i + 1) {
                zoom = i + 1;
                k86_logf("camera: zoom %dx", (uint32_t)zoom);
            }
            return;
        }
    }
    if (dx * dx + dy * dy < (BUTTON_R + 24) * (BUTTON_R + 24)) {
        if (video_mode) {
            if (rec_active())
                stop_recording();
            else if (start_recording())
                say("Couldn't start recording");
        } else if (!job) {
            shoot = 1;
        }
    } else if (video_mode && !rec_active() && p.y >= kind_y() - 12 && p.y < kind_y() + PILL_H + 12 && p.x >= kind_x() &&
               p.x < kind_x() + PILL_W * 2) {
        quality = p.x >= kind_x() + PILL_W;
        k86_logf("camera: %s video", quality ? "quality" : "smooth");
    } else if (!rec_active() && p.y >= pill_y() - 12 && p.y < pill_y() + PILL_H + 12 && p.x >= pill_x() &&
               p.x < pill_x() + PILL_W * 2) {
        video_mode = p.x >= pill_x() + PILL_W;
        k86_logf("camera: %s mode", video_mode ? "video" : "photo");
    } else if (have_thumb && p.x >= thumb_x() - 16 && p.x < thumb_x() + THUMB + 16 &&
               p.y >= thumb_y() - 16 && p.y < thumb_y() + THUMB + 16) {
        k86_log("camera: opening Gallery");
        k86_app_open("Gallery");
    } else if (p.y < strip_y()) {
        bright_reset();
        focus_x = p.x;
        focus_y = p.y;
        aim_until = k86_uptime_ms() + AIM_MS;
        if (!focus_active())
            focus_on(p.x, p.y);
    }
}

int main(void)
{
    struct k86_header h;
    if (k86_window_open(&win))
        return 1;
    canvas = (struct gfx_surface){ win.canvas, win.w, win.h, win.stride };
    k86_window_bare(1);                         /* no header bar: the whole window under the status bar */
    memset(&h, 0, sizeof(h));
    strcpy(h.title, "Camera");
    k86_header(&h);
    have_camera = cam_open() == 0;
    if (have_camera) {
        k86_timer_set(FRAME_MS);
        focus_open();
        have_thumb = photo_thumb(thumb);
        k86_log("camera: open");
    } else {
        cam_close();
        k86_log("camera: no camera here");
        draw_message("No camera found");
    }
    for (;;) {
        struct k86_event ev;
        if (k86_wait_event(&ev)) {
            cam_close();
            return 1;
        }
        switch (ev.type) {
        case K86_EVENT_POINTER:
            pointer(&ev);
            if (leave)
                goto close;
            break;
        case K86_EVENT_TIMER:
            timer_event();
            break;
        case K86_EVENT_RESIZE:
            canvas.w = ev.x;
            canvas.h = ev.y;
            if (!have_camera)
                draw_message("No camera found");
            break;
        case K86_EVENT_THEME:
            if (!have_camera)
                draw_message("No camera found");
            break;
        case K86_EVENT_CLOSE:
        close:
            if (rec_active())
                stop_recording();           /* a video being recorded: keep what there is */
            if (job)
                job_finish();               /* a photo still being made: wait for it, and keep it */
            focus_close();
            cam_close();
            return 0;
        default:
            break;
        }
    }
}

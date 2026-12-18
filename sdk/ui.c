/* LiteKern Go — the apps' kit (ui.h): the top bar, and cards of rows. */
#include "sdk/ui.h"
#include <stdlib.h>
#include <time.h>
#include "kernel/loader.h"
#include "kernel/string.h"
#include "kernel/text.h"
#include "kernel/theme.h"
#include "kernel/widget.h"

#define GAP 28                          /* between cards */
#define TOP 4                           /* above the first one */
#define SLOP 24                         /* px a finger moves before it's a drag (a scroll) */
#define BACK_D 72

/* Colours the theme hasn't got. In the light style the page is greyer than other
 * apps', so the white cards show. */
uint32_t ui_bg(void)
{
    return theme_get()->light ? 0xf0f0f3 : theme_get()->window_bg;
}

uint32_t ui_card_colour(void)
{
    return theme_get()->light ? 0xffffff : 0x323237;
}

uint32_t ui_lit_colour(void)
{
    return gfx_mix(theme_get()->ink, ui_card_colour(), theme_get()->light ? 18 : 24);
}

uint32_t ui_divider_colour(void)
{
    return theme_get()->light ? 0xe4e4e7 : 0x44444a;
}

void ui_disc(struct gfx_surface *s, int cx, int cy, int r, uint32_t colour)
{
    gfx_thick_line(s, cx, cy, cx, cy, 2 * r, colour);      /* a line of no length is its two round ends */
}

void ui_round_corners(struct gfx_surface *s, struct gfx_rect r, int rad, uint32_t back)
{
    for (int y = 0; y < rad; y++)
        for (int x = 0; x < rad; x++) {
            int dx = 2 * (rad - x) - 1, dy = 2 * (rad - y) - 1;     /* from the corner's centre, in half pixels */
            int over = dx * dx + dy * dy - 4 * rad * rad;           /* about 4 * rad for each half pixel outside */
            int a = over / rad * 255 / 8 + 128;                     /* how much of the pixel is outside the circle */
            if (a <= 0)
                continue;
            a = a > 255 ? 255 : a;
            for (int c = 0; c < 4; c++) {
                int px = c & 1 ? r.x + r.w - 1 - x : r.x + x, py = c & 2 ? r.y + r.h - 1 - y : r.y + y;
                if (px >= 0 && py >= 0 && px < s->w && py < s->h) {
                    uint32_t *p = &s->px[(size_t)py * (size_t)s->stride + (size_t)px];
                    *p = gfx_mix(back, *p, (uint32_t)a);
                }
            }
        }
}

static uint32_t off_colour(void)                           /* a switch off, an empty track */
{
    return theme_get()->light ? 0xd4d4d6 : 0x55555a;
}

void ui_switch(struct gfx_surface *s, int right, int cy, int on)
{
    int w = 96, h = 52, x = right - w;
    gfx_fill_round_rect(s, x, cy - h / 2, w, h, h / 2, on ? theme_get()->accent_bg : off_colour());
    ui_disc(s, on ? right - h / 2 : x + h / 2, cy, h / 2 - 6, 0xffffff);
}

void ui_slider(struct gfx_surface *s, int x, int cy, int w, int percent, int held)
{
    const struct theme *t = theme_get();
    int kx = x + w * percent / 100;
    gfx_fill_round_rect(s, x, cy - 7, w, 14, 7, off_colour());
    gfx_fill_round_rect(s, x, cy - 7, kx - x + 7, 14, 7, t->accent_bg);
    if (t->light)                       /* a white knob on a white card: a rim */
        ui_disc(s, kx, cy, UI_KNOB_R + 2, 0xb5b5ba);
    ui_disc(s, kx, cy, UI_KNOB_R, held ? gfx_mix(t->accent_bg, 0xffffff, 90) : 0xffffff);
}

/* --- the bar -------------------------------------------------------------------------------- */

static struct gfx_surface window;
static char bar_title[48];
static const char *bar_word;            /* the action, or NULL */
static int bar_back, bar_dim;
static int bar_held;                    /* a finger went down on the bar: on what (enum ui_tapped), or -1 */
static int bar_lit;                     /* what shows pressed */

void ui_bind(const struct gfx_surface *w)
{
    window = *w;
}

struct gfx_surface ui_body(void)
{
    return gfx_sub(&window, (struct gfx_rect){ 0, UI_BAR_H, window.w, window.h - UI_BAR_H });
}

void ui_bar_set(const char *title, int back)
{
    int n = 0;
    for (; title[n] && n < (int)sizeof(bar_title) - 1; n++)
        bar_title[n] = title[n];
    bar_title[n] = '\0';
    bar_back = back;
    bar_word = 0;
    bar_lit = 0;
}

void ui_bar_action(const char *label)
{
    bar_word = label;
}

const char ui_bar_dots[] = "";

static int action_x(void)
{
    if (bar_word == ui_bar_dots)
        return window.w - UI_SIDE - 48;
    return window.w - UI_SIDE - UI_PAD - text_width(bar_word, TEXT_BODY);
}

static void bar_draw(void)
{
    const struct theme *t = theme_get();
    int left = UI_SIDE + 8, right = UI_SIDE + 8;      /* what the title keeps clear of at each end */
    gfx_fill_rect(&window, 0, 0, window.w, UI_BAR_H, ui_bg());
    if (bar_back) {
        int bx = UI_SIDE, by = (UI_BAR_H - BACK_D) / 2, cx = bx + BACK_D / 2, cy = by + BACK_D / 2;
        uint32_t c = bar_lit == UI_TAPPED_BACK ? t->button_active : t->light ? 0xdededf : 0x3c3c41;
        gfx_fill_round_rect(&window, bx, by, BACK_D, BACK_D, BACK_D / 2, c);
        gfx_thick_line(&window, cx + 5, cy - 12, cx - 7, cy, 5, t->fg);
        gfx_thick_line(&window, cx - 7, cy, cx + 5, cy + 12, 5, t->fg);
        left = bx + BACK_D + 24;
    }
    if (bar_word == ui_bar_dots) {
        if (bar_lit == UI_TAPPED_ACTION)
            ui_disc(&window, window.w - UI_SIDE - BACK_D / 2, UI_BAR_H / 2, BACK_D / 2, t->button_active);
        for (int i = -1; i <= 1; i++)
            ui_disc(&window, window.w - UI_SIDE - BACK_D / 2, UI_BAR_H / 2 + 16 * i, 5, t->fg);
        right = UI_SIDE + BACK_D + 24;
    } else if (bar_word) {
        text_draw(&window, action_x(), (UI_BAR_H - text_height(TEXT_BODY)) / 2, bar_word, TEXT_BODY,
                  bar_lit == UI_TAPPED_ACTION ? t->fg : t->accent);
        right = window.w - action_x() + 24;
    }
    /* The title in the middle of the screen: as much room left of it as right, whatever's there. */
    int side = left > right ? left : right, room = window.w - 2 * side, tw = text_width(bar_title, TEXT_HEADING);
    if (tw > room)
        tw = room;
    text_draw_fit(&window, (window.w - tw) / 2, (UI_BAR_H - text_height(TEXT_HEADING)) / 2, bar_title, room,
                  TEXT_HEADING, t->fg);
    if (bar_dim > 0)
        gfx_darken(&window, 0, 0, window.w, UI_BAR_H, (uint32_t)bar_dim);
}

/* --- turning pages: the new one slides in over the old (forward), or the old slides off it (back) --------- */

#define TURN_MS 300
#define TURN_SHADE 90                   /* the page underneath, darkened at most this much */
static uint32_t *turn_old, *turn_new;
static int turn_dir, turn_w, turn_h;
static uint32_t turn_asked;

void ui_page_turn(int forward)
{
    if (!window.px)
        return;
    int n = window.w * window.h;
    if (!turn_old || turn_w * turn_h < n) {
        free(turn_old);
        free(turn_new);
        turn_old = malloc((size_t)n * 4);
        turn_new = malloc((size_t)n * 4);
        if (!turn_old || !turn_new) {
            free(turn_old);
            turn_old = turn_new = 0;
            return;
        }
    }
    turn_w = window.w;
    turn_h = window.h;
    for (int y = 0; y < turn_h; y++)        /* the page as it is: what it turns from */
        memcpy(turn_old + (size_t)y * turn_w, window.px + (size_t)y * window.stride, (size_t)turn_w * 4);
    turn_dir = forward ? 1 : -1;
    turn_asked = k86_uptime_ms();
}

int ui_turn_pending(void)
{
    if (turn_dir && (k86_uptime_ms() - turn_asked > 1500 || window.w != turn_w || window.h != turn_h))
        turn_dir = 0;                       /* nothing was drawn for it in time, or the window changed */
    return turn_dir != 0;
}

static int turn_ease(int t)                 /* 0..1024: quick, then settling softly */
{
    if (t >= TURN_MS)
        return 1024;
    int u = 1024 - t * 1024 / TURN_MS;
    return 1024 - (int)((int64_t)u * u / 1024 * u / 1024 * u / 1024);
}

/* One row of one page, `dx` px along, darkened by `shade` (0..255), into out (the part that shows). */
static void turn_row(uint32_t *out, const uint32_t *src, int w, int dx, int shade)
{
    int x0 = dx > 0 ? dx : 0, x1 = dx + w < w ? dx + w : w;
    if (x1 <= x0)
        return;
    if (!shade) {
        memcpy(out + x0, src + x0 - dx, (size_t)(x1 - x0) * 4);
        return;
    }
    uint32_t keep = (uint32_t)(256 - shade);
    for (int x = x0; x < x1; x++) {
        uint32_t c = src[x - dx];
        out[x] = (((c & 0xff00ff) * keep >> 8) & 0xff00ff) | (((c & 0xff00) * keep >> 8) & 0xff00);
    }
}

void ui_turn_run(int top)
{
    if (!ui_turn_pending())
        return;
    int w = window.w, h = window.h, dir = turn_dir;
    turn_dir = 0;
    for (int y = 0; y < h; y++)             /* the new page, as it was drawn */
        memcpy(turn_new + (size_t)y * w, window.px + (size_t)y * window.stride, (size_t)w * 4);
    uint32_t t0 = k86_uptime_ms();
    for (;;) {
        uint32_t f0 = k86_uptime_ms();
        int k = turn_ease((int)(f0 - t0));
        /* forward: the old page underneath, edging left and darkening; the new one over it from the right.
         * back: the new page underneath, coming back from the left; the old one over it, off to the right. */
        const uint32_t *under = dir > 0 ? turn_old : turn_new, *over = dir > 0 ? turn_new : turn_old;
        int p = dir > 0 ? k : 1024 - k;     /* how far the top page has come in: 1024 all there */
        int dx_over = w * (1024 - p) / 1024, dx_under = -(w * 3 / 10) * p / 1024, shade = TURN_SHADE * p / 1024;
        for (int y = top; y < h; y++) {
            uint32_t *out = window.px + (size_t)y * window.stride;
            turn_row(out, under + (size_t)y * w, w, dx_under, shade);
            turn_row(out, over + (size_t)y * w, w, dx_over, 0);
            if (dx_over > 0 && dx_over < w)  /* a soft shadow along the top page's edge */
                for (int x = dx_over - 1, a = 60; x >= 0 && a > 0; x--, a -= 6) {
                    uint32_t c = out[x], keep = (uint32_t)(256 - a);
                    out[x] = (((c & 0xff00ff) * keep >> 8) & 0xff00ff) | (((c & 0xff00) * keep >> 8) & 0xff00);
                }
        }
        if (top > 0)                        /* the bar: the new page's */
            for (int y = 0; y < top; y++)
                memcpy(window.px + (size_t)y * window.stride, turn_new + (size_t)y * w, (size_t)w * 4);
        k86_present(0, 0, w, h);
        if (k >= 1024)
            break;
        while (k86_uptime_ms() - f0 < 16) {
            struct timespec ts = { 0, 2000000 };
            nanosleep(&ts, 0);
        }
    }
}

void ui_present_page(int dim)
{
    bar_dim = dim;
    bar_draw();                         /* after the body: over anything that ran up into it */
    if (ui_turn_pending())
        ui_turn_run(UI_BAR_H);          /* a page change: it slides (the bar just changes) */
    else
        k86_present(0, 0, window.w, window.h);
}

void ui_present(int x, int y, int w, int h)
{
    k86_present(x, y + UI_BAR_H, w, h);
}

static int bar_at(int x, int y)
{
    if (y < 0 || y >= UI_BAR_H)
        return UI_TAPPED_NOTHING;
    if (bar_back && x < UI_SIDE + BACK_D + 24)
        return UI_TAPPED_BACK;
    return bar_word && x >= action_x() - 32 ? UI_TAPPED_ACTION : UI_TAPPED_NOTHING;
}

int ui_bar_pointer(const struct k86_event *ev, enum ui_tapped *tapped)
{
    struct wg_pointer p = wg_pointer_make(ev->x, ev->y, ev->buttons, ev->changed, ev->time_ms);
    *tapped = UI_TAPPED_NOTHING;
    if (p.down)
        bar_held = p.y >= UI_BAR_H ? 0 : bar_at(p.x, p.y) ? bar_at(p.x, p.y) : -1;
    if (!bar_held)
        return 0;                       /* the page's, even if it drags up over the bar */
    int over = bar_held > 0 && bar_at(p.x, p.y) == bar_held;
    int lit = p.held && over ? bar_held : 0;
    if (!p.held) {
        if (p.up && over)
            *tapped = (enum ui_tapped)bar_held;
        bar_held = 0;
    }
    if (lit != bar_lit) {
        bar_lit = lit;
        bar_draw();
        k86_present(0, 0, window.w, UI_BAR_H);
    }
    return 1;
}

/* --- rows ----------------------------------------------------------------------------------- */

#define RING_R 20

struct gfx_rect ui_busy_ring(struct gfx_surface *s, struct gfx_rect r, uint32_t back)
{
    int cx = r.x + r.w - UI_PAD - RING_R, cy = r.y + r.h / 2;
    struct gfx_rect square = { cx - RING_R - 2, cy - RING_R - 2, 2 * RING_R + 5, 2 * RING_R + 5 };
    gfx_fill_rect(s, square.x, square.y, square.w, square.h, back);
    loader_draw(s, cx, cy, RING_R, 5, theme_get()->accent, k86_uptime_ms());
    return square;
}

void ui_row_draw(struct gfx_surface *s, struct gfx_rect r, const struct ui_row *row)
{
    const struct theme *t = theme_get();
    int x = r.x + UI_PAD, right = r.x + r.w - UI_PAD, cy = r.y + (r.h - (row->meter ? UI_METER_H : 0)) / 2;
    int ty = cy - text_height(TEXT_BODY) / 2;
    if (row->meter) {
        int bw = r.w - 2 * UI_PAD, fw = bw * (row->meter > 100 ? 100 : row->meter) / 100, by = r.y + r.h - 28;
        gfx_fill_round_rect(s, x, by, bw, 12, 6, t->light ? 0xe2e2e6 : 0x55555a);
        gfx_fill_round_rect(s, x, by, fw > 12 ? fw : 12, 12, 6, t->accent_bg);
    }
    if (row->icon_px) {
        int side = row->icon_side ? row->icon_side : K86_ICON;
        gfx_blit_alpha_scaled(s, (struct gfx_rect){ x, cy - UI_ICON_SIZE / 2, UI_ICON_SIZE, UI_ICON_SIZE }, row->icon_px,
                              side, side, side, 255);
        x += UI_ICON_SIZE + 24;
    } else if (row->icon != UI_ICON_NONE) {
        ui_icon_draw(s, row->icon, x, cy - UI_ICON_SIZE / 2);
        x += UI_ICON_SIZE + 24;
    }
    if (row->kind == UI_NAV) {
        gfx_thick_line(s, right - 12, cy - 10, right - 2, cy, 4, t->fg_dim);
        gfx_thick_line(s, right - 2, cy, right - 12, cy + 10, 4, t->fg_dim);
        right -= 32;
    } else if (row->kind == UI_CHOICE && row->on) {         /* the tick */
        gfx_thick_line(s, right - 30, cy, right - 20, cy + 11, 5, t->accent);
        gfx_thick_line(s, right - 20, cy + 11, right - 2, cy - 12, 5, t->accent);
        right -= 48;
    } else if (row->kind == UI_SWITCH) {
        ui_switch(s, right, cy, row->on);
        right -= 120;
    } else if (row->kind == UI_NETWORK && row->busy) {
        /* the ring's own square is filled first: the card, as this row shows it, is under it */
        int px = right - 2, py = cy - 30;
        uint32_t back = px >= 0 && px < s->w && py >= 0 && py < s->h ? s->px[py * s->stride + px] : ui_card_colour();
        ui_busy_ring(s, r, back);
        right -= 2 * RING_R + 24;
    } else if (row->kind == UI_NETWORK) {
        right -= 36;
        for (int i = 0; i < 4; i++)         /* the signal */
            gfx_fill_round_rect(s, right + i * 10, cy + 6 - i * 7, 6, 8 + i * 7, 2,
                                i < row->bars ? t->fg : gfx_mix(t->fg, ui_card_colour(), 55));
        right -= 24;
        if (row->locked) {                  /* a small padlock */
            int cx = right - 12;
            gfx_thick_line(s, cx - 7, cy - 3, cx - 7, cy - 9, 3, t->fg_dim);
            gfx_thick_line(s, cx - 7, cy - 9, cx - 3, cy - 13, 3, t->fg_dim);
            gfx_thick_line(s, cx - 3, cy - 13, cx + 3, cy - 13, 3, t->fg_dim);
            gfx_thick_line(s, cx + 3, cy - 13, cx + 7, cy - 9, 3, t->fg_dim);
            gfx_thick_line(s, cx + 7, cy - 9, cx + 7, cy - 3, 3, t->fg_dim);
            gfx_fill_round_rect(s, cx - 12, cy - 3, 25, 18, 5, t->fg_dim);
            right -= 40;
        }
    }
    uint32_t colour = row->kind == UI_ACTION ? t->accent : row->kind == UI_DANGER ? t->destructive : t->fg;
    if (row->sub) {
        ty = cy - (text_height(TEXT_BODY) + text_height(TEXT_SMALL) + 4) / 2;
        text_draw_fit(s, x, ty + text_height(TEXT_BODY) + 4, row->sub, right - x, TEXT_SMALL,
                      row->bad ? t->destructive : t->fg_dim);
    }
    int lw = text_draw_fit(s, x, ty, row->label, right - x, TEXT_BODY, colour);
    if ((row->kind == UI_NAV || row->kind == UI_VALUE) && row->value) {
        int room = right - x - lw - 24, vw = text_width(row->value, TEXT_BODY);
        if (vw > room)
            vw = room;
        if (vw > 0)
            text_draw_fit(s, right - vw, ty, row->value, vw, TEXT_BODY, t->fg_dim);
    }
}

/* --- tabs and buttons ---------------------------------------------------------------------- */

static const char *const *tab_names;
static int tab_selected;

static void draw_tabs_back(struct gfx_surface *s, struct gfx_rect r, int arg, int lit)
{
    (void)arg, (void)lit;
    gfx_fill_round_rect(s, r.x, r.y, r.w, r.h, r.h / 2, ui_card_colour());
}

static void draw_tab(struct gfx_surface *s, struct gfx_rect r, int i, int lit)
{
    const struct theme *t = theme_get();
    int on = tab_selected == i;
    if (on || lit)
        gfx_fill_round_rect(s, r.x, r.y, r.w, r.h, r.h / 2, on ? t->accent_bg : ui_lit_colour());
    text_draw_fit(s, r.x + (r.w - text_width(tab_names[i], TEXT_BOLD)) / 2, r.y + (r.h - text_height(TEXT_BOLD)) / 2,
                  tab_names[i], r.w, TEXT_BOLD, on ? t->accent_fg : t->fg);
}

void ui_tabs(struct ui_list *l, const char *const *names, int n, int selected, int id_base)
{
    tab_names = names;
    tab_selected = selected;
    struct gfx_rect bar = ui_space(l, UI_TABS_H);
    ui_target(l, bar, UI_NONE, draw_tabs_back, 0);
    for (int i = 0; i < n; i++)
        ui_target(l, (struct gfx_rect){ bar.x + 6 + i * (bar.w - 12) / n, bar.y + 6, (bar.w - 12) / n, bar.h - 12 },
                  id_base + i, draw_tab, i);
}

void ui_pill_draw(struct gfx_surface *s, struct gfx_rect r, const char *label, enum ui_pill style, int lit)
{
    const struct theme *t = theme_get();
    uint32_t bg = style == UI_PILL_PRIMARY ? t->accent_bg : style == UI_PILL_DANGER ? t->destructive : ui_card_colour();
    uint32_t fg = style == UI_PILL_SECONDARY ? t->fg : t->accent_fg;
    if (lit)
        bg = style == UI_PILL_SECONDARY ? ui_lit_colour() : gfx_mix(t->fg, bg, 50);
    gfx_fill_round_rect(s, r.x, r.y, r.w, r.h, r.h / 2, bg);
    text_draw(s, r.x + (r.w - text_width(label, TEXT_HEADING)) / 2, r.y + (r.h - text_height(TEXT_HEADING)) / 2, label,
              TEXT_HEADING, fg);
}

/* A triangle pointing right (dir 1) or left (dir -1), h tall, its tip at x + dir * w. */
static void triangle(struct gfx_surface *s, int x, int cy, int w, int h, int dir, uint32_t c)
{
    for (int i = 0; i < h; i++) {
        int yy = cy - h / 2 + i, d = i < h / 2 ? i : h - 1 - i;        /* how far from the top or bottom edge */
        int len = 1 + w * 2 * d / h;
        if (dir > 0)
            gfx_fill_rect(s, x, yy, len, 1, c);
        else
            gfx_fill_rect(s, x - len + 1, yy, len, 1, c);
    }
}

void ui_round_button(struct gfx_surface *s, int cx, int cy, int d, enum ui_glyph glyph, int primary, int lit)
{
    const struct theme *t = theme_get();
    uint32_t bg = primary ? t->accent_bg : t->light ? 0xdededf : 0x44444a;
    uint32_t fg = primary ? t->accent_fg : t->fg;
    if (lit)
        bg = gfx_mix(t->fg, bg, 40);
    ui_disc(s, cx, cy, d / 2, bg);
    ui_glyph_draw(s, cx, cy, d, glyph, fg);
}

void ui_glyph_draw(struct gfx_surface *s, int cx, int cy, int d, enum ui_glyph glyph, uint32_t fg)
{
    int g = d * 3 / 10;                 /* the symbol's half height */
    int bar = g / 3 + 2;                /* previous and next: a bar and a triangle, 2 g across together */
    switch (glyph) {
    case UI_GLYPH_PLAY:
        triangle(s, cx - g / 2, cy, g * 3 / 2, 2 * g, 1, fg);
        break;
    case UI_GLYPH_PAUSE:
        gfx_fill_rect(s, cx - g * 2 / 3 - g / 3, cy - g, g * 2 / 3, 2 * g, fg);
        gfx_fill_rect(s, cx + g / 3, cy - g, g * 2 / 3, 2 * g, fg);
        break;
    case UI_GLYPH_PREV:
        gfx_fill_rect(s, cx - g, cy - g, bar, 2 * g, fg);
        triangle(s, cx + g - 1, cy, 2 * g - bar - 2, 2 * g, -1, fg);
        break;
    case UI_GLYPH_NEXT:
        gfx_fill_rect(s, cx + g - bar, cy - g, bar, 2 * g, fg);
        triangle(s, cx - g, cy, 2 * g - bar - 2, 2 * g, 1, fg);
        break;
    }
}

void ui_show(struct ui_list *l, int id, int view_h)
{
    for (int i = 0; i < l->n; i++) {
        struct gfx_rect r = l->item[i].r;
        if (l->item[i].type != UI_ITEM_ROW || l->item[i].row.id != id)
            continue;
        l->view_h = view_h;
        if (r.y + r.h > view_h)             /* below: put it a third of the way down */
            l->scroll = r.y - view_h / 3;   /* ui_draw keeps it within the page */
    }
}

void ui_reset(struct ui_list *l)
{
    l->scroll = 0;
    l->pressed = l->focus = UI_NONE;
    l->dragging = 0;
    l->glide = 0;
}

void ui_clear(struct ui_list *l, int width)
{
    l->n = l->card = l->open = 0;
    l->y = TOP;
    l->width = width;
}

static struct ui_item *add(struct ui_list *l, enum ui_item_type type, struct gfx_rect r)
{
    static struct ui_item spare;        /* a full list: what's over is dropped */
    struct ui_item *it = l->n < UI_ITEMS ? &l->item[l->n++] : &spare;
    *it = (struct ui_item){ .type = type, .r = r };
    return it;
}

void ui_add(struct ui_list *l, struct ui_row row)
{
    int h = (row.sub ? UI_ROW2_H : UI_ROW_H) + (row.meter ? UI_METER_H : 0);
    struct ui_item *it = add(l, UI_ITEM_ROW, (struct gfx_rect){ UI_SIDE, l->y, l->width - 2 * UI_SIDE, h });
    it->row = row;
    it->card = l->card;
    l->open = 1;
    l->y += h;
}

void ui_gap(struct ui_list *l)
{
    if (!l->open)
        return;
    l->open = 0;
    l->card++;
    l->y += GAP;
}

void ui_caption(struct ui_list *l, const char *text)
{
    ui_gap(l);
    int h = text_height(TEXT_SMALL);
    add(l, UI_ITEM_TEXT, (struct gfx_rect){ UI_SIDE + UI_PAD, l->y, l->width - 2 * (UI_SIDE + UI_PAD), h })->text = text;
    l->y += h + 10;
}

void ui_note(struct ui_list *l, const char *text, int bad)
{
    ui_gap(l);
    int y = l->y - GAP + 12, h = text_height(TEXT_SMALL);
    struct ui_item *it = add(l, UI_ITEM_TEXT,
                             (struct gfx_rect){ UI_SIDE + UI_PAD, y, l->width - 2 * (UI_SIDE + UI_PAD), h });
    it->text = text;
    it->bad = bad;
    l->y = y + h + GAP;
}

struct gfx_rect ui_space(struct ui_list *l, int h)
{
    ui_gap(l);
    struct gfx_rect r = { UI_SIDE, l->y, l->width - 2 * UI_SIDE, h };
    l->y += h + GAP;
    return r;
}

struct gfx_rect ui_block(struct ui_list *l, int h)
{
    struct gfx_rect r = ui_space(l, h);
    add(l, UI_ITEM_CARD, r);
    return r;
}

void ui_target(struct ui_list *l, struct gfx_rect r, int id, ui_draw_fn draw, int arg)
{
    struct ui_item *it = add(l, UI_ITEM_TARGET, r);
    it->row.id = id;
    it->draw = draw;
    it->arg = arg;
}

static int tappable(const struct ui_item *it)
{
    return (it->type == UI_ITEM_ROW || it->type == UI_ITEM_TARGET) && it->row.id != UI_NONE;
}

static int max_scroll(const struct ui_list *l)
{
    int end = 0;
    for (int i = 0; i < l->n; i++)
        if (l->item[i].r.y + l->item[i].r.h > end)
            end = l->item[i].r.y + l->item[i].r.h;
    end += l->n ? UI_PAD : 0;
    return end > l->view_h ? end - l->view_h : 0;
}

static void set_scroll(struct ui_list *l, int s)
{
    int most = max_scroll(l);
    s = s > most ? most : s;
    s = s < 0 ? 0 : s;
    if (s != l->scroll) {
        l->scroll = s;
        l->dirty = 1;
    }
}

void ui_draw(struct ui_list *l, struct gfx_surface *s)
{
    const struct theme *t = theme_get();
    l->view_h = s->h;
    set_scroll(l, l->scroll);           /* the page may have got shorter, or the view taller */
    gfx_fill_rect(s, 0, 0, s->w, s->h, ui_bg());
    for (int i = 0; i < l->n; i++) {
        const struct ui_item *it = &l->item[i];
        struct gfx_rect at = it->r;
        at.y -= l->scroll;
        int seen = at.y < s->h && at.y + at.h > 0;
        if (it->type == UI_ITEM_TEXT) {
            if (seen)
                text_draw_fit(s, at.x, at.y, it->text, at.w, TEXT_SMALL, it->bad ? t->destructive : t->fg_dim);
            continue;
        }
        if (it->type == UI_ITEM_CARD) {
            if (seen)
                gfx_fill_round_rect(s, at.x, at.y, at.w, at.h, UI_RADIUS, ui_card_colour());
            continue;
        }
        if (it->type == UI_ITEM_TARGET) {
            if (at.y - UI_PAD < s->h && at.y + at.h + UI_PAD > 0)      /* its ring may reach out */
                it->draw(s, at, it->arg, i == l->pressed || i == l->focus);
            continue;
        }
        int end = i;                    /* this card's last row */
        while (end + 1 < l->n && l->item[end + 1].type == UI_ITEM_ROW && l->item[end + 1].card == it->card)
            end++;
        struct gfx_rect card = at;
        card.h = l->item[end].r.y + l->item[end].r.h - it->r.y;
        if (card.y < s->h && card.y + card.h > 0) {
            gfx_fill_rect(s, card.x, card.y, card.w, card.h, ui_card_colour());
            for (int k = i; k <= end; k++) {
                struct gfx_rect r = l->item[k].r;
                r.y -= l->scroll;
                if ((k == l->pressed || k == l->focus) && !l->item[k].row.quiet)
                    gfx_fill_rect(s, r.x, r.y, r.w, r.h, ui_lit_colour());
                if (k > i) {            /* a divider, from where the text starts */
                    int in = UI_PAD + (l->item[k].row.icon != UI_ICON_NONE || l->item[k].row.icon_px ? UI_ICON_SIZE + 24 : 0);
                    gfx_fill_rect(s, r.x + in, r.y, r.w - in, 1, ui_divider_colour());
                }
                ui_row_draw(s, r, &l->item[k].row);
            }
            gfx_round_corners(s, card.x, card.y, card.w, card.h, UI_RADIUS, ui_bg());
        }
        i = end;
    }
    l->dirty = 0;
}

static int item_at(const struct ui_list *l, int x, int y)
{
    y += l->scroll;
    for (int i = l->n - 1; i >= 0; i--) {   /* the last added is on top */
        struct gfx_rect r = l->item[i].r;
        if (tappable(&l->item[i]) && x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h)
            return i;
    }
    return UI_NONE;
}

int ui_pointer(struct ui_list *l, const struct k86_event *ev)
{
    struct wg_pointer p = wg_pointer_make(ev->x, ev->y, ev->buttons, ev->changed, ev->time_ms);
    if (p.down) {
        l->press_y = l->glide_y = p.y;
        l->glide_ms = p.time_ms;
        l->glide = 0;                   /* a finger stops a glide */
        l->scroll0 = l->scroll;
        l->dragging = 0;
        l->focus = UI_NONE;
        l->pressed = item_at(l, p.x, p.y);
        l->dirty = 1;
        return UI_NONE;
    }
    if (p.held && !l->dragging && (p.y - l->press_y > SLOP || l->press_y - p.y > SLOP)) {
        l->dragging = 1;                /* it scrolls, and taps nothing */
        l->pressed = UI_NONE;
        l->dirty = 1;
    }
    if (p.held && l->dragging) {
        uint32_t dt = p.time_ms - l->glide_ms;
        if (dt > 0) {                   /* the finger's speed, for a glide */
            l->glide = (l->glide + (int32_t)((p.y - l->glide_y) * 256 / (int)dt)) / 2;
            l->glide_ms = p.time_ms;
            l->glide_y = p.y;
        }
        set_scroll(l, l->scroll0 - (p.y - l->press_y));
        return UI_NONE;
    }
    if (!p.up)
        return UI_NONE;
    int was = l->pressed;
    l->pressed = UI_NONE;
    if (l->dragging) {
        l->dragging = 0;
        if (p.time_ms - l->glide_ms > 80)
            l->glide = 0;               /* it stopped before it let go */
        l->glide_ms = p.time_ms;
        return UI_NONE;
    }
    l->glide = 0;
    if (was == UI_NONE)
        return UI_NONE;
    l->dirty = 1;
    return was == item_at(l, p.x, p.y) ? l->item[was].row.id : UI_NONE;
}

int ui_key(struct ui_list *l, const struct key_event *k)
{
    if (!k->pressed || !l->n)
        return UI_NONE;
    if (k->key == KEY_ENTER)
        return l->focus != UI_NONE ? l->item[l->focus].row.id : UI_NONE;
    if (k->key != KEY_UP && k->key != KEY_DOWN)
        return UI_NONE;
    int step = k->key == KEY_DOWN ? 1 : -1;
    int i = l->focus != UI_NONE ? l->focus + step : step > 0 ? 0 : l->n - 1;
    while (i >= 0 && i < l->n && !tappable(&l->item[i]))
        i += step;
    if (i < 0 || i >= l->n)
        return UI_NONE;
    l->focus = i;
    struct gfx_rect r = l->item[i].r;   /* into view */
    if (r.y < l->scroll)
        set_scroll(l, r.y);
    else if (r.y + r.h > l->scroll + l->view_h)
        set_scroll(l, r.y + r.h - l->view_h);
    l->dirty = 1;
    return UI_NONE;
}

void ui_wheel(struct ui_list *l, int notches)
{
    set_scroll(l, l->scroll + notches * UI_ROW_H);
}

int ui_gliding(const struct ui_list *l)
{
    return l->glide != 0;
}

void ui_tick(struct ui_list *l, uint32_t now_ms)
{
    if (!l->glide)
        return;
    uint32_t dt = now_ms - l->glide_ms;
    dt = dt > 50 ? 50 : dt;
    l->glide_ms = now_ms;
    int before = l->scroll;
    set_scroll(l, l->scroll - (int)(l->glide * (int32_t)dt / 256));
    for (uint32_t s = 0; s < (dt + 8) / 16; s++)
        l->glide = l->glide * 94 / 100;
    if ((l->glide > -8 && l->glide < 8) || l->scroll == before)
        l->glide = 0;
}

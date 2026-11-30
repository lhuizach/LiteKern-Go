/* LiteKern Go — Settings' own kit (ui.h): the top bar, and cards of rows. */
#include "apps/settings/ui.h"
#include "kernel/string.h"
#include "kernel/text.h"
#include "kernel/theme.h"
#include "kernel/widget.h"

#define RADIUS 28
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

static uint32_t pressed_colour(void)
{
    return gfx_mix(theme_get()->ink, ui_card_colour(), theme_get()->light ? 18 : 24);
}

static uint32_t divider_colour(void)
{
    return theme_get()->light ? 0xe4e4e7 : 0x44444a;
}

/* --- the bar -------------------------------------------------------------------------------- */

static struct gfx_surface window;
static char bar_title[48];
static int bar_back, bar_dim;
static int bar_held;                    /* a finger went down on the bar: 1 on the back button, 2 beside it */
static int bar_lit;                     /* the back button shows pressed */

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
    bar_lit = 0;
}

static void bar_draw(void)
{
    const struct theme *t = theme_get();
    int x = UI_SIDE + 8;
    gfx_fill_rect(&window, 0, 0, window.w, UI_BAR_H, ui_bg());
    if (bar_back) {
        int bx = UI_SIDE, by = (UI_BAR_H - BACK_D) / 2, cx = bx + BACK_D / 2, cy = by + BACK_D / 2;
        uint32_t c = bar_lit ? t->button_active : t->light ? 0xdededf : 0x3c3c41;
        gfx_fill_round_rect(&window, bx, by, BACK_D, BACK_D, BACK_D / 2, c);
        gfx_thick_line(&window, cx + 5, cy - 12, cx - 7, cy, 5, t->fg);
        gfx_thick_line(&window, cx - 7, cy, cx + 5, cy + 12, 5, t->fg);
        x = bx + BACK_D + 24;
    }
    text_draw_fit(&window, x, (UI_BAR_H - text_height(TEXT_HEADING)) / 2, bar_title, window.w - x - UI_SIDE,
                  TEXT_HEADING, t->fg);
    if (bar_dim > 0)
        gfx_darken(&window, 0, 0, window.w, UI_BAR_H, (uint32_t)bar_dim);
}

void ui_present_page(int dim)
{
    bar_dim = dim;
    bar_draw();                         /* after the body: over anything that ran up into it */
    k86_present(0, 0, window.w, window.h);
}

void ui_present(int x, int y, int w, int h)
{
    k86_present(x, y + UI_BAR_H, w, h);
}

static int on_back(int x, int y)
{
    return bar_back && x < UI_SIDE + BACK_D + 24 && y >= 0 && y < UI_BAR_H;
}

int ui_bar_pointer(const struct k86_event *ev, int *back)
{
    struct wg_pointer p = wg_pointer_make(ev->x, ev->y, ev->buttons, ev->changed, ev->time_ms);
    *back = 0;
    if (p.down)
        bar_held = p.y < UI_BAR_H ? (on_back(p.x, p.y) ? 1 : 2) : 0;
    if (!bar_held)
        return 0;                       /* the page's, even if it drags up over the bar */
    int lit = bar_held == 1 && p.held && on_back(p.x, p.y);
    if (!p.held) {
        *back = bar_held == 1 && p.up && on_back(p.x, p.y);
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

void ui_row_draw(struct gfx_surface *s, struct gfx_rect r, const struct ui_row *row)
{
    const struct theme *t = theme_get();
    int x = r.x + UI_PAD, right = r.x + r.w - UI_PAD, cy = r.y + r.h / 2, ty = cy - text_height(TEXT_BODY) / 2;
    if (row->icon != UI_ICON_NONE) {
        ui_icon_draw(s, row->icon, x, cy - UI_ICON_SIZE / 2);
        x += UI_ICON_SIZE + 24;
    }
    if (row->kind == UI_NAV) {
        gfx_thick_line(s, right - 12, cy - 10, right - 2, cy, 4, t->fg_dim);
        gfx_thick_line(s, right - 2, cy, right - 12, cy + 10, 4, t->fg_dim);
        right -= 32;
    } else if (row->on) {               /* the tick */
        gfx_thick_line(s, right - 30, cy, right - 20, cy + 11, 5, t->accent);
        gfx_thick_line(s, right - 20, cy + 11, right - 2, cy - 12, 5, t->accent);
        right -= 48;
    }
    int lw = text_draw_fit(s, x, ty, row->label, right - x, TEXT_BODY, t->fg);
    if (row->kind == UI_NAV && row->value) {
        int room = right - x - lw - 24, vw = text_width(row->value, TEXT_BODY);
        if (vw > room)
            vw = room;
        if (vw > 0)
            text_draw_fit(s, right - vw, ty, row->value, vw, TEXT_BODY, t->fg_dim);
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

void ui_add(struct ui_list *l, struct ui_row row)
{
    if (l->n >= UI_ITEMS)
        return;
    l->open = 1;
    l->item[l->n++] = (struct ui_item){
        .r = { UI_SIDE, l->y, l->width - 2 * UI_SIDE, UI_ROW_H }, .row = row, .card = l->card,
    };
    l->y += UI_ROW_H;
}

void ui_gap(struct ui_list *l)
{
    if (!l->open)
        return;
    l->open = 0;
    l->card++;
    l->y += GAP;
}

void ui_note(struct ui_list *l, const char *text)
{
    ui_gap(l);
    if (l->n >= UI_ITEMS)
        return;
    int y = l->y - GAP + 12, h = text_height(TEXT_SMALL);
    l->item[l->n++] = (struct ui_item){ .r = { UI_SIDE + UI_PAD, y, l->width - 2 * (UI_SIDE + UI_PAD), h },
                                        .note = text };
    l->y = y + h + GAP;
}

static int max_scroll(const struct ui_list *l)
{
    int end = l->n ? l->item[l->n - 1].r.y + l->item[l->n - 1].r.h + UI_PAD : 0;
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
        if (it->note) {
            text_draw_fit(s, it->r.x, it->r.y - l->scroll, it->note, it->r.w, TEXT_SMALL, t->fg_dim);
            continue;
        }
        int end = i;                    /* this card's last row */
        while (end + 1 < l->n && !l->item[end + 1].note && l->item[end + 1].card == it->card)
            end++;
        struct gfx_rect card = it->r;
        card.y -= l->scroll;
        card.h = l->item[end].r.y + l->item[end].r.h - it->r.y;
        if (card.y < s->h && card.y + card.h > 0) {
            gfx_fill_rect(s, card.x, card.y, card.w, card.h, ui_card_colour());
            for (int k = i; k <= end; k++) {
                struct gfx_rect r = l->item[k].r;
                r.y -= l->scroll;
                if (k == l->pressed || k == l->focus)
                    gfx_fill_rect(s, r.x, r.y, r.w, r.h, pressed_colour());
                if (k > i) {            /* a divider, from where the text starts */
                    int in = UI_PAD + (l->item[k].row.icon != UI_ICON_NONE ? UI_ICON_SIZE + 24 : 0);
                    gfx_fill_rect(s, r.x + in, r.y, r.w - in, 1, divider_colour());
                }
                ui_row_draw(s, r, &l->item[k].row);
            }
            gfx_round_corners(s, card.x, card.y, card.w, card.h, RADIUS, ui_bg());
        }
        i = end;
    }
    l->dirty = 0;
}

static int item_at(const struct ui_list *l, int x, int y)
{
    y += l->scroll;
    for (int i = 0; i < l->n; i++) {
        struct gfx_rect r = l->item[i].r;
        if (!l->item[i].note && x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h)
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
    while (i >= 0 && i < l->n && l->item[i].note)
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

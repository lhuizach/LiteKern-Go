/* LiteKern Go — Settings' own kit (docs/SETTINGS-PLAN.md): the bar along the top, and
 * pages made of cards of rows.
 *
 * The bar: the app has no header bar of the shell's (kerns.json "bare"), so it draws one:
 * the page's title, and a round back button below the main list. Every page draws into
 * the body under it and shows itself with ui_present_page() / ui_present(), in the
 * body's own coordinates.
 *
 * A list (struct ui_list): ui_clear(), then rows from the top; rows in a row share a
 * card until ui_gap() or ui_note() ends it. The list draws itself, scrolls with a drag
 * (gliding after a flick) and says which row was tapped, by its id. Building it again
 * keeps where it's scrolled to and what's pressed, so a page can build on every draw. */
#ifndef LKX_SETTINGS_UI_H
#define LKX_SETTINGS_UI_H

#include "kernel/gfx.h"
#include "sdk/kern86.h"

#define UI_BAR_H 112
#define UI_SIDE 24                      /* beside a card */
#define UI_PAD 24                       /* inside one */
#define UI_ROW_H 96
#define UI_ITEMS 32
#define UI_NONE (-1)
/* How much wg_dialog_show darkens what's behind it, at a dialog's `appear` (0..256):
 * the bar darkens with the body. */
#define WG_DIALOG_DIM(appear) (120 * (appear) / 256)

uint32_t ui_bg(void);                   /* a page's background */
uint32_t ui_card_colour(void);

/* --- the bar, and showing the page --- */
void ui_bind(const struct gfx_surface *window);     /* the whole window, and again when it resizes */
struct gfx_surface ui_body(void);                   /* what's under the bar */
void ui_bar_set(const char *title, int back);
/* The bar and the whole body. dim: 0..255, as a dialog over the body darkens it. */
void ui_present_page(int dim);
void ui_present(int x, int y, int w, int h);        /* part of the body */
/* A pointer event in the window's coordinates. 1 if the bar took it; *back is set when
 * its back button was tapped. */
int ui_bar_pointer(const struct k86_event *ev, int *back);

/* --- rows --- */
enum ui_icon { UI_ICON_NONE, UI_ICON_WIFI, UI_ICON_DISPLAY, UI_ICON_LOCK, UI_ICON_BATTERY, UI_ICON_CLOCK,
               UI_ICON_PHONE };
/* The coloured square with its symbol, UI_ICON_SIZE across, at x, y (icons.c). */
#define UI_ICON_SIZE 60
void ui_icon_draw(struct gfx_surface *s, enum ui_icon icon, int x, int y);

enum ui_kind {
    UI_NAV,                             /* opens a page: its value and a chevron */
    UI_CHOICE,                          /* one of several: a tick on the chosen one */
};

struct ui_row {
    enum ui_kind kind;
    int id;
    const char *label;                  /* these must last as long as the list */
    const char *value;                  /* UI_NAV: may be NULL */
    enum ui_icon icon;
    int on;                             /* UI_CHOICE: the chosen one */
};

/* A row's contents in r, on a card already drawn. */
void ui_row_draw(struct gfx_surface *s, struct gfx_rect r, const struct ui_row *row);

struct ui_item {
    struct gfx_rect r;                  /* in the page, before scrolling */
    struct ui_row row;
    const char *note;                   /* not NULL: a footnote, not a row */
    int card;                           /* rows with the same number share one */
};

struct ui_list {
    struct ui_item item[UI_ITEMS];
    int n, y, card, open;               /* building */
    int width, view_h;                  /* of the surface last drawn on */
    int scroll;
    int pressed, focus;                 /* an item, or UI_NONE: under a finger, picked by the keys */
    int press_y, scroll0, dragging;
    int32_t glide;                      /* a flick's speed: px a ms x 256 */
    uint32_t glide_ms;
    int glide_y;
    int dirty;
};

void ui_reset(struct ui_list *l);       /* a page just opened: at the top, nothing pressed */
void ui_clear(struct ui_list *l, int width);
void ui_add(struct ui_list *l, struct ui_row row);
void ui_gap(struct ui_list *l);
void ui_note(struct ui_list *l, const char *text);
void ui_draw(struct ui_list *l, struct gfx_surface *s);    /* the background too */
/* These return the id of the row chosen, or UI_NONE, and set dirty when to redraw.
 * Pointer events are in the body's coordinates. */
int ui_pointer(struct ui_list *l, const struct k86_event *ev);
int ui_key(struct ui_list *l, const struct key_event *k);
void ui_wheel(struct ui_list *l, int notches);
int ui_gliding(const struct ui_list *l);
void ui_tick(struct ui_list *l, uint32_t now_ms);

#endif

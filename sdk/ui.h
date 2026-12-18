/* LiteKern Go — the apps' kit (docs/SETTINGS-PLAN.md, docs/UI-OVERHAUL-PLAN.md): the bar along the top, and
 * pages made of cards of rows.
 *
 * The bar: the app has no header bar of the shell's (kerns.json "bare"), so it draws one:
 * the page's title in the middle, and a round back button below the main list. Every page draws into
 * the body under it and shows itself with ui_present_page() / ui_present(), in the
 * body's own coordinates.
 *
 * A list (struct ui_list): ui_clear(), then what's on it from the top. Rows one after
 * another share a card until anything else, or ui_gap(), ends it. A page with something
 * of its own (a slider, wallpapers, a preview) makes room with ui_block() (a plain card)
 * or ui_space(), and puts targets there, which draw themselves. The list draws itself,
 * scrolls with a drag (gliding after a flick) and says which row or target was tapped,
 * by its id. Building it again keeps where it's scrolled to and what's pressed, so a
 * page can build on every draw. */
#ifndef LKX_SDK_UI_H
#define LKX_SDK_UI_H

#include "kernel/gfx.h"
#include "sdk/kern86.h"

#define UI_BAR_H 112
#define UI_SIDE 24                      /* beside a card */
#define UI_PAD 24                       /* inside one */
#define UI_ROW_H 96
#define UI_ROW2_H 112                   /* a row with a second line */
#define UI_METER_H 24                   /* what a meter adds to a row */
#define UI_ITEMS 144                    /* Music's library may have 128 songs */
#define UI_RADIUS 28
#define UI_NONE (-1)
/* How much wg_dialog_show darkens what's behind it, at a dialog's `appear` (0..256):
 * the bar darkens with the body. */
#define WG_DIALOG_DIM(appear) (120 * (appear) / 256)

uint32_t ui_bg(void);                   /* a page's background */
uint32_t ui_card_colour(void);
uint32_t ui_lit_colour(void);           /* a card's colour under a finger */
uint32_t ui_divider_colour(void);
/* Anti-aliased: gfx_fill_circle's edges are hard. */
void ui_disc(struct gfx_surface *s, int cx, int cy, int r, uint32_t colour);
/* A switch, its right end at `right`; a slider's track from x, w wide, at `percent`
 * of the way, its knob lit while it's held. */
void ui_switch(struct gfx_surface *s, int right, int cy, int on);
void ui_slider(struct gfx_surface *s, int x, int cy, int w, int percent, int held);
#define UI_KNOB_R 24
/* The loading ring of a busy row, drawn over again in r (the row as shown) to turn it;
 * back: what's under it. Returns the square it drew in. */
struct gfx_rect ui_busy_ring(struct gfx_surface *s, struct gfx_rect r, uint32_t back);

/* Round off a drawn picture's corners (radius rad, what's around it: back). */
void ui_round_corners(struct gfx_surface *s, struct gfx_rect r, int rad, uint32_t back);

/* --- the bar, and showing the page --- */
void ui_bind(const struct gfx_surface *window);     /* the whole window, and again when it resizes */
struct gfx_surface ui_body(void);                   /* what's under the bar */
void ui_bar_set(const char *title, int back);       /* and no action */
extern const char ui_bar_dots[];        /* as the action: three dots, for a menu */
void ui_bar_action(const char *label);              /* a word at the bar's right end */
/* The bar and the whole body. dim: 0..255, as a dialog over the body darkens it. */
void ui_present_page(int dim);
/* A page change: call before drawing the new page (forward: deeper; else back up). The next ui_present_page()
 * slides the new page in over the old one, or the old one off it. An app that presents for itself calls
 * ui_turn_run(the height of its own bar) instead, when ui_turn_pending(). The window must be bound (ui_bind). */
void ui_page_turn(int forward);
int ui_turn_pending(void);
void ui_turn_run(int top);
void ui_present(int x, int y, int w, int h);        /* part of the body */
/* A pointer event in the window's coordinates. 1 if the bar took it; *tapped says what
 * was tapped, if anything. */
enum ui_tapped { UI_TAPPED_NOTHING, UI_TAPPED_BACK, UI_TAPPED_ACTION };
int ui_bar_pointer(const struct k86_event *ev, enum ui_tapped *tapped);

struct ui_list;
/* --- tabs and buttons, drawn on a page --- */
#define UI_TABS_H 72
/* A pill of tabs along the page (a space of UI_TABS_H); each tab is tapped by id_base + its place. */
void ui_tabs(struct ui_list *l, const char *const *names, int n, int selected, int id_base);
enum ui_pill { UI_PILL_PRIMARY, UI_PILL_SECONDARY, UI_PILL_DANGER };
/* A full-height round-ended button: the accent, the card's colour, or red; lit: under a finger. */
void ui_pill_draw(struct gfx_surface *s, struct gfx_rect r, const char *label, enum ui_pill style, int lit);

/* A round button d across, centred on cx, cy: a symbol in it; primary: in the accent. */
enum ui_glyph { UI_GLYPH_PREV, UI_GLYPH_NEXT, UI_GLYPH_PLAY, UI_GLYPH_PAUSE };
void ui_round_button(struct gfx_surface *s, int cx, int cy, int d, enum ui_glyph glyph, int primary, int lit);
/* The symbol alone, sized for a button d across: for a page with colours of its own. */
void ui_glyph_draw(struct gfx_surface *s, int cx, int cy, int d, enum ui_glyph glyph, uint32_t colour);

/* --- rows --- */
enum ui_icon { UI_ICON_NONE, UI_ICON_WIFI, UI_ICON_DISPLAY, UI_ICON_LOCK, UI_ICON_BATTERY, UI_ICON_CLOCK,
               UI_ICON_PHONE, UI_ICON_PICTURE };
/* The coloured square with its symbol, UI_ICON_SIZE across, at x, y (uiicons.c). */
#define UI_ICON_SIZE 60
void ui_icon_draw(struct gfx_surface *s, enum ui_icon icon, int x, int y);

enum ui_kind {
    UI_NAV,                             /* opens a page: its value and a chevron */
    UI_CHOICE,                          /* one of several: a tick on the chosen one */
    UI_SWITCH,
    UI_ACTION,                          /* does something: its label in the accent */
    UI_DANGER,                          /* the same, in red */
    UI_VALUE,                           /* only tells: a label and its value */
    UI_NETWORK,                         /* a Wi-Fi network: its signal bars, and a lock if it's secured */
};

struct ui_row {
    enum ui_kind kind;
    int id;
    const char *label;                  /* these must last as long as the list */
    const char *value;                  /* UI_NAV: may be NULL */
    const char *sub;                    /* a second line, dim: may be NULL */
    enum ui_icon icon;
    int on;                             /* UI_CHOICE: the chosen one; UI_SWITCH */
    int bars, locked;                   /* UI_NETWORK: 1 to 4 */
    int bad;                            /* the second line in red */
    int busy;                           /* UI_NETWORK: being joined: the loading ring, not the bars */
    int meter;                          /* 1 to 100: a thin bar that full under it (the row is taller) */
    int quiet;                          /* it doesn't light under a finger */
    const uint32_t *icon_px;            /* an app's own icon (K86_ICON square, ARGB) in place of `icon`: Task Manager */
    int icon_side;                      /* icon_px's size, if not K86_ICON: Music's album art */
};

/* A row's contents in r, on a card already drawn. */
void ui_row_draw(struct gfx_surface *s, struct gfx_rect r, const struct ui_row *row);

/* A target draws itself in r (as scrolled); lit: it's under a finger. */
typedef void (*ui_draw_fn)(struct gfx_surface *s, struct gfx_rect r, int arg, int lit);

enum ui_item_type { UI_ITEM_ROW, UI_ITEM_TEXT, UI_ITEM_CARD, UI_ITEM_TARGET };

struct ui_item {
    enum ui_item_type type;
    struct gfx_rect r;                  /* in the page, before scrolling */
    struct ui_row row;                  /* a row; a target uses its id alone */
    const char *text;                   /* a caption or footnote */
    int bad;                            /* ... in red */
    int card;                           /* rows with the same number share one */
    ui_draw_fn draw;                    /* a target */
    int arg;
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

/* After building: scroll so the row with this id shows, in a view view_h tall. */
void ui_show(struct ui_list *l, int id, int view_h);
void ui_reset(struct ui_list *l);       /* a page just opened: at the top, nothing pressed */
void ui_clear(struct ui_list *l, int width);
void ui_add(struct ui_list *l, struct ui_row row);
void ui_gap(struct ui_list *l);
void ui_caption(struct ui_list *l, const char *text);      /* above a card */
void ui_note(struct ui_list *l, const char *text, int bad);   /* a footnote, below one */
struct gfx_rect ui_block(struct ui_list *l, int h);        /* a plain card: its place */
struct gfx_rect ui_space(struct ui_list *l, int h);        /* the same, with no card */
/* Something to draw (and to tap, unless id is UI_NONE) at r, in the page. */
void ui_target(struct ui_list *l, struct gfx_rect r, int id, ui_draw_fn draw, int arg);
void ui_draw(struct ui_list *l, struct gfx_surface *s);    /* the background too */
/* These return the id of the row chosen, or UI_NONE, and set dirty when to redraw.
 * Pointer events are in the body's coordinates. */
int ui_pointer(struct ui_list *l, const struct k86_event *ev);
int ui_key(struct ui_list *l, const struct key_event *k);
void ui_wheel(struct ui_list *l, int notches);
int ui_gliding(const struct ui_list *l);
void ui_tick(struct ui_list *l, uint32_t now_ms);

#endif

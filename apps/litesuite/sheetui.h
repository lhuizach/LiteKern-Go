/* A spreadsheet on the screen: the grid, the bar showing the picked cell (and
 * what's being typed into it), and the sheets' tabs. No system calls: the app
 * says where it is drawn and whether it's being edited, passes taps, drags and
 * keys in, and shows any `message` left behind. */
#ifndef LITESUITE_SHEETUI_H
#define LITESUITE_SHEETUI_H

#include "xlsx.h"
#include "kernel/gfx.h"

#define SU_ENTRY_MAX 1024               /* characters typed into one cell */
#define SU_SHEETS 100

struct sheet_ui {
    struct xl_book *book;
    /* the app's to keep right */
    struct gfx_rect area;               /* all of it */
    int editing, keyboard;
    /* where we are */
    int sheet;
    int row, col;                       /* the picked cell (a merged one's first) */
    int sx, sy;                         /* the grid's scroll, px */
    int tab_scroll;
    struct { int row, col, sx, sy; } kept[SU_SHEETS];
    /* what's being typed, if anything */
    int typing;
    int to_sheet, to_row, to_col;       /* where it will go */
    uint32_t entry[SU_ENTRY_MAX];
    int n, cursor;
    int entry_scroll;
    int pointed;                        /* a tapped cell's name just put in: where it starts, else -1 */
    int started_n;                      /* to see whether anything was typed */
    uint32_t started[SU_ENTRY_MAX];
    int drag_tabs;                      /* the drag under way is on the tabs */
    const char *message;                /* for the user; the app takes it */
};

void sheet_ui_init(struct sheet_ui *u, struct xl_book *b);
void sheet_ui_draw(struct sheet_ui *u, struct gfx_surface *s);

/* A tap at a point of the surface. */
void sheet_ui_tap(struct sheet_ui *u, int x, int y);
/* A drag: it starts at a point, then moves by dx, dy (the finger's way). */
void sheet_ui_drag_start(struct sheet_ui *u, int x, int y);
void sheet_ui_drag(struct sheet_ui *u, int dx, int dy);
/* The picked cell into view. */
void sheet_ui_show(struct sheet_ui *u);

/* Typing. kernel/input.h's key codes for sheet_ui_key; 1 if it was ours. */
void sheet_ui_type(struct sheet_ui *u, uint32_t c);
int sheet_ui_key(struct sheet_ui *u, int key);
/* ASCII from the tool row: operators, or "SUM(". */
void sheet_ui_insert(struct sheet_ui *u, const char *text);
/* The SUM button: the numbers above (else beside), added up. */
void sheet_ui_sum(struct sheet_ui *u);
/* What's typed goes into its cell. 1 done (or nothing to do), 0 refused: it
 * stays being typed, and `message` says why. */
int sheet_ui_commit(struct sheet_ui *u);
void sheet_ui_cancel(struct sheet_ui *u);
void sheet_ui_history(struct sheet_ui *u, int redo);
/* Something would be lost by leaving. */
int sheet_ui_dirty(const struct sheet_ui *u);

/* For the tests: where a cell is on the surface (0 if scrolled out of sight),
 * and the bar's two buttons. */
int sheet_ui_cell_rect(const struct sheet_ui *u, int row, int col, struct gfx_rect *out);
struct gfx_rect sheet_ui_done_rect(const struct sheet_ui *u);
struct gfx_rect sheet_ui_cancel_rect(const struct sheet_ui *u);
struct gfx_rect sheet_ui_bar_rect(const struct sheet_ui *u);
struct gfx_rect sheet_ui_tab_rect(const struct sheet_ui *u, int sheet);

#endif

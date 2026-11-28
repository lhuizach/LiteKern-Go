/* The spreadsheet on the screen (sheetui.h). Like a Word document's page, the
 * cells are drawn on white, whatever the theme. */
#include "sheetui.h"
#include "xlfmt.h"
#include "kernel/input.h"
#include "kernel/text.h"
#include "kernel/theme.h"

#include <stdio.h>
#include <string.h>

#define HEAD_H 44                       /* the columns' letters */
#define ROW_H 60
#define NUM_W 76                        /* the rows' numbers */
#define BAR_H 84                        /* the picked cell */
#define TABS_H 76
#define NAME_W 112
#define KEY_D 68                        /* the bar's two buttons */
#define PAD 8                           /* inside a cell */
#define SHOWN_MAX 256                   /* characters of a cell that can be drawn */

#define PAPER 0xffffffu
#define GRID  0xd6d6dau
#define HEADS 0xf0f0f2u
#define INK   0x1e1e22u
#define DIM   0x6a6a72u
#define PICK  0x1a5fb4u
#define PICK_PALE 0xdbe8fau

#define T() theme_get()

/* --- the shape of things -------------------------------------------------------------- */

static const struct xl_sheet *here(const struct sheet_ui *u) { return &u->book->sheet[u->sheet]; }

static int tabs_shown(const struct sheet_ui *u)
{
    int n = 0;
    for (int i = 0; i < u->book->nsheet; i++)
        n += !u->book->sheet[i].hidden;
    return n > 1 && !(u->editing && u->keyboard);
}

static struct gfx_rect tabs_rect(const struct sheet_ui *u)
{
    int h = tabs_shown(u) ? TABS_H : 0;
    return (struct gfx_rect){ u->area.x, u->area.y + u->area.h - h, u->area.w, h };
}

struct gfx_rect sheet_ui_bar_rect(const struct sheet_ui *u)
{
    return (struct gfx_rect){ u->area.x, tabs_rect(u).y - BAR_H, u->area.w, BAR_H };
}

/* The cells, without their numbers and letters. */
static struct gfx_rect grid_rect(const struct sheet_ui *u)
{
    struct gfx_rect bar = sheet_ui_bar_rect(u);
    int h = bar.y - u->area.y - HEAD_H;
    return (struct gfx_rect){ u->area.x + NUM_W, u->area.y + HEAD_H, u->area.w - NUM_W, h > 0 ? h : 0 };
}

static int char_px(void)
{
    int w = text_width("0", TEXT_SMALL);
    return w > 0 ? w : 14;
}

static int col_width(const struct xl_sheet *s, int col)
{
    float chars = s->default_width > 0 ? s->default_width : 8.43f;
    for (int i = 0; i < s->ncols; i++)
        if (col >= s->cols[i].first && col <= s->cols[i].last) {
            if (s->cols[i].hidden)
                return 0;
            if (s->cols[i].width > 0)
                chars = s->cols[i].width;
        }
    int w = (int)(chars * (float)(char_px() + 2)) + 2 * PAD;    /* room for a date in an ordinary one */
    return w < 56 ? 56 : w > 520 ? 520 : w;
}

/* How many columns and rows there are to scroll over. */
static int cols_there(const struct sheet_ui *u)
{
    int n = here(u)->columns + 6;
    if (n < u->col + 6)
        n = u->col + 6;
    return n < 26 ? 26 : n > XL_MAX_COLS ? XL_MAX_COLS : n;
}

static int rows_there(const struct sheet_ui *u)
{
    int n = here(u)->rows + 30;
    if (n < u->row + 30)
        n = u->row + 30;
    return n < 50 ? 50 : n > XL_MAX_ROWS ? XL_MAX_ROWS : n;
}

/* A column's left edge, from the first's. */
static long col_left(const struct xl_sheet *s, int col)
{
    long x = 0;
    for (int c = 0; c < col; c++)
        x += col_width(s, c);
    return x;
}

static void clamp_scroll(struct sheet_ui *u)
{
    struct gfx_rect g = grid_rect(u);
    long mx = col_left(here(u), cols_there(u)) - g.w, my = (long)rows_there(u) * ROW_H - g.h;
    if (u->sx > mx)
        u->sx = (int)mx;
    if (u->sy > my)
        u->sy = (int)my;
    if (u->sx < 0)
        u->sx = 0;
    if (u->sy < 0)
        u->sy = 0;
}

/* Where a cell (or the block it's merged into) is, scrolled out of sight or not. */
static struct gfx_rect cell_box(const struct sheet_ui *u, const struct xl_range *r)
{
    struct gfx_rect g = grid_rect(u);
    const struct xl_sheet *s = here(u);
    long x = col_left(s, r->c0), w = 0;
    for (int c = r->c0; c <= r->c1 && w < 4000; c++)
        w += col_width(s, c);
    long y = (long)r->r0 * ROW_H, h = (long)(r->r1 - r->r0 + 1) * ROW_H;
    return (struct gfx_rect){ (int)(g.x + x - u->sx), (int)(g.y + y - u->sy), (int)w, (int)(h > 4000 ? 4000 : h) };
}

int sheet_ui_cell_rect(const struct sheet_ui *u, int row, int col, struct gfx_rect *out)
{
    struct xl_range r;
    xl_anchor(here(u), &row, &col, &r);
    *out = cell_box(u, &r);
    struct gfx_rect g = grid_rect(u);
    return out->w > 0 && out->x < g.x + g.w && out->y < g.y + g.h && out->x + out->w > g.x && out->y + out->h > g.y;
}

void sheet_ui_show(struct sheet_ui *u)
{
    int row = u->row, col = u->col;
    struct xl_range r;
    xl_anchor(here(u), &row, &col, &r);
    struct gfx_rect g = grid_rect(u);
    long x = col_left(here(u), col), w = col_width(here(u), col), y = (long)row * ROW_H;
    if (x < u->sx)
        u->sx = (int)x;
    else if (x + w > u->sx + g.w)
        u->sx = (int)(x + w - g.w < x ? x + w - g.w : x);
    if (y < u->sy)
        u->sy = (int)y;
    else if (y + ROW_H > u->sy + g.h)
        u->sy = (int)(y + ROW_H - g.h);
    clamp_scroll(u);
}

void sheet_ui_init(struct sheet_ui *u, struct xl_book *b)
{
    memset(u, 0, sizeof(*u));
    u->book = b;
    u->sheet = b->active;
    u->pointed = -1;
}

/* --- text ----------------------------------------------------------------------------- */

/* UTF-8 as the font's bytes; line breaks become spaces. Returns the length. */
static int display(const char *s, char *out, int room)
{
    int n = 0, len = (int)strlen(s);
    for (int i = 0; i < len && n < room - 1;) {
        uint32_t cp;
        i += text_utf8_next(s + i, len - i, &cp);
        int b = cp == '\n' || cp == '\t' || cp == '\r' ? ' ' : text_byte(cp);
        out[n++] = b < 0 ? TEXT_MISSING[0] : (char)b;
    }
    out[n] = 0;
    return n;
}

static void draw_text(struct gfx_surface *s, int x, int y, const char *text, int bold, uint32_t colour)
{
    text_draw(s, x, y, text, TEXT_SMALL, colour);
    if (bold)                           /* the small face has no bold of its own */
        text_draw(s, x + 1, y, text, TEXT_SMALL, colour);
}

/* --- the grid ------------------------------------------------------------------------- */

static int merged_at(const struct xl_sheet *s, int row, int col)
{
    for (int i = 0; i < s->nmerge; i++) {
        const struct xl_range *r = &s->merge[i];
        if (row >= r->r0 && row <= r->r1 && col >= r->c0 && col <= r->c1)
            return 1;
    }
    return 0;
}

static int empty_at(const struct xl_sheet *s, int row, int col)
{
    const struct xl_cell *c = xl_get(s, row, col);
    return (!c || c->now.value.type == XL_EMPTY) && !merged_at(s, row, col);
}

static int aligned(const struct sheet_ui *u, const struct xl_cell *c)
{
    int a = c->now.style < u->book->nstyle ? u->book->style[c->now.style].align : 0;
    if (a)
        return a;
    return c->now.value.type == XL_NUMBER ? 3 : c->now.value.type == XL_STRING ? 1 : 2;
}

/* A cell's words, in its box. Left-aligned words run on over empty neighbours,
 * as spreadsheets do; a number that won't fit says so with #s. */
static void cell_text(const struct sheet_ui *u, struct gfx_surface *clip, struct gfx_rect g, const struct xl_cell *c,
                      struct gfx_rect box, int may_spill)
{
    char utf8[SHOWN_MAX * 4], text[SHOWN_MAX];
    xl_shown(u->book, c, utf8, sizeof(utf8));
    if (!utf8[0])
        return;
    display(utf8, text, sizeof(text));
    const struct xl_style *st = c->now.style < u->book->nstyle ? &u->book->style[c->now.style] : 0;
    int bold = st && st->bold, align = aligned(u, c);
    int w = text_width(text, TEXT_SMALL) + bold, room = box.w - 2 * PAD;
    if (w > room && c->now.value.type == XL_NUMBER) {
        int fits = 0;
        char shorter[64];
        for (int digits = 8; digits >= 2 && !fits && st && st->numfmt == 0; digits--) {
            xlfmt_plain(c->now.value.num, digits, shorter, sizeof(shorter));
            if (text_width(shorter, TEXT_SMALL) + bold <= room) {
                strcpy(text, shorter);
                fits = 1;
            }
        }
        if (!fits) {
            int each = char_px(), n = room / (each ? each : 1);
            n = n < 1 ? 1 : n > 40 ? 40 : n;
            memset(text, '#', (size_t)n);
            text[n] = 0;
        }
        w = text_width(text, TEXT_SMALL) + bold;
    }
    int right = box.x + box.w;
    if (w > room && may_spill && align == 1 && c->now.value.type == XL_STRING)
        for (int k = c->col + 1; k < c->col + 12 && right - box.x - 2 * PAD < w; k++) {
            if (!empty_at(here(u), c->row, k))
                break;
            right += col_width(here(u), k);
        }
    int x = align == 3 ? box.x + box.w - PAD - w : align == 2 ? box.x + (box.w - w) / 2 : box.x + PAD;
    if (x < box.x + PAD && c->now.value.type != XL_STRING)
        x = box.x + PAD;
    if (w > room)
        x = box.x + PAD;
    struct gfx_rect in = { box.x + 2, box.y + 1, right - box.x - 4, box.h - 1 };
    /* only what's inside the grid */
    if (in.x < g.x)
        in.w -= g.x - in.x, in.x = g.x;
    if (in.y < g.y)
        in.h -= g.y - in.y, in.y = g.y;
    if (in.x + in.w > g.x + g.w)
        in.w = g.x + g.w - in.x;
    if (in.y + in.h > g.y + g.h)
        in.h = g.y + g.h - in.y;
    if (in.w <= 0 || in.h <= 0)
        return;
    if (right > box.x + box.w)          /* the lines it runs over */
        gfx_fill_rect(clip, in.x, in.y, in.w, in.h - 1, st && st->fill != XL_NO_COLOUR ? st->fill : PAPER);
    struct gfx_surface sub = gfx_sub(clip, in);
    uint32_t ink = c->now.value.type == XL_ERROR ? 0xb02020u : st && st->colour != XL_NO_COLOUR ? st->colour : INK;
    draw_text(&sub, x - in.x, box.y + (ROW_H - text_height(TEXT_SMALL)) / 2 - in.y, text, bold, ink);
}

/* A surface that only the rectangle r of s can be drawn on, drawn on with
 * coordinates of its own. */
static void fill_in(struct gfx_surface *s, struct gfx_rect g, struct gfx_rect r, uint32_t colour)
{
    int x0 = r.x > g.x ? r.x : g.x, y0 = r.y > g.y ? r.y : g.y;
    int x1 = r.x + r.w < g.x + g.w ? r.x + r.w : g.x + g.w, y1 = r.y + r.h < g.y + g.h ? r.y + r.h : g.y + g.h;
    if (x1 > x0 && y1 > y0)
        gfx_fill_rect(s, x0, y0, x1 - x0, y1 - y0, colour);
}

static void grid_draw(struct sheet_ui *u, struct gfx_surface *s)
{
    const struct xl_sheet *sh = here(u);
    struct gfx_rect g = grid_rect(u);
    fill_in(s, g, g, PAPER);
    gfx_fill_rect(s, u->area.x, u->area.y, u->area.w, HEAD_H, HEADS);
    gfx_fill_rect(s, u->area.x, g.y, NUM_W, g.h, HEADS);

    int ncols = cols_there(u), nrows = rows_there(u);
    int first = 0;
    long left = 0;
    while (first < ncols - 1 && left + col_width(sh, first) <= u->sx)
        left += col_width(sh, first++);
    int r0 = u->sy / ROW_H, r1 = (u->sy + g.h) / ROW_H;
    if (r1 >= nrows)
        r1 = nrows - 1;

    /* fills and lines, then words (which may run over lines), then merged blocks */
    int x = (int)(g.x + left - u->sx), last = first;
    for (int c = first; c < ncols && x < g.x + g.w; c++) {
        int w = col_width(sh, c);
        for (int r = r0; w && r <= r1; r++) {
            const struct xl_cell *cell = xl_get(sh, r, c);
            struct gfx_rect box = { x, g.y + r * ROW_H - u->sy, w, ROW_H };
            if (cell && cell->now.style < u->book->nstyle && u->book->style[cell->now.style].fill != XL_NO_COLOUR)
                fill_in(s, g, box, u->book->style[cell->now.style].fill);
            fill_in(s, g, (struct gfx_rect){ box.x, box.y + ROW_H - 1, w, 1 }, GRID);
            fill_in(s, g, (struct gfx_rect){ box.x + w - 1, box.y, 1, ROW_H }, GRID);
        }
        x += w;
        last = c;
    }
    for (int r = r0; r <= r1; r++) {
        /* words may come in from a column to the left of what's seen */
        int from = first > 11 ? first - 11 : 0;
        long cx = g.x + col_left(sh, from) - u->sx;
        for (int c = from; c <= last; c++) {
            int w = col_width(sh, c);
            const struct xl_cell *cell = xl_get(sh, r, c);
            if (cell && w && !merged_at(sh, r, c))
                cell_text(u, s, g, cell, (struct gfx_rect){ (int)cx, g.y + r * ROW_H - u->sy, w, ROW_H }, 1);
            cx += w;
        }
    }
    for (int i = 0; i < sh->nmerge; i++) {
        const struct xl_range *m = &sh->merge[i];
        if (m->r0 > r1 || m->r1 < r0 || m->c0 > last || m->c1 < first)
            continue;
        struct gfx_rect box = cell_box(u, m);
        const struct xl_cell *cell = xl_get(sh, m->r0, m->c0);
        uint32_t bg = cell && cell->now.style < u->book->nstyle && u->book->style[cell->now.style].fill != XL_NO_COLOUR
                          ? u->book->style[cell->now.style].fill : PAPER;
        fill_in(s, g, box, GRID);
        fill_in(s, g, (struct gfx_rect){ box.x, box.y, box.w - 1, box.h - 1 }, bg);
        if (cell) {
            struct gfx_rect line = { box.x, box.y + (box.h - ROW_H) / 2, box.w, ROW_H };
            cell_text(u, s, g, cell, line, 0);
        }
    }

    /* the picked cell */
    struct gfx_rect p;
    int shown = u->sheet == (u->typing ? u->to_sheet : u->sheet);
    struct xl_range pr = { 0 };
    int prow = u->row, pcol = u->col;
    xl_anchor(sh, &prow, &pcol, &pr);
    p = cell_box(u, &pr);
    if (shown && p.w) {
        fill_in(s, g, (struct gfx_rect){ p.x - 2, p.y - 2, p.w + 3, 4 }, PICK);
        fill_in(s, g, (struct gfx_rect){ p.x - 2, p.y + p.h - 3, p.w + 3, 4 }, PICK);
        fill_in(s, g, (struct gfx_rect){ p.x - 2, p.y - 2, 4, p.h + 3 }, PICK);
        fill_in(s, g, (struct gfx_rect){ p.x + p.w - 3, p.y - 2, 4, p.h + 3 }, PICK);
    }

    /* the letters and numbers */
    struct gfx_rect heads = { g.x, u->area.y, g.w, HEAD_H };
    x = (int)(g.x + left - u->sx);
    for (int c = first; c <= last; c++) {
        int w = col_width(sh, c);
        if (!w)
            continue;
        char name[8];
        xl_column_name(c, name);
        int picked = c >= pr.c0 && c <= pr.c1;
        fill_in(s, heads, (struct gfx_rect){ x, heads.y, w, HEAD_H }, picked ? PICK_PALE : HEADS);
        fill_in(s, heads, (struct gfx_rect){ x + w - 1, heads.y, 1, HEAD_H }, GRID);
        struct gfx_rect in = { x > g.x ? x : g.x, heads.y, 0, HEAD_H };
        in.w = (x + w < g.x + g.w ? x + w : g.x + g.w) - in.x;
        if (in.w > 0) {
            struct gfx_surface sub = gfx_sub(s, in);
            /* in the middle of what shows of the column */
            draw_text(&sub, (in.w - text_width(name, TEXT_SMALL)) / 2, (HEAD_H - text_height(TEXT_SMALL)) / 2, name,
                      picked, picked ? PICK : DIM);
        }
        x += w;
    }
    struct gfx_surface numbers = gfx_sub(s, (struct gfx_rect){ u->area.x, g.y, NUM_W, g.h });
    for (int r = r0; r <= r1; r++) {
        char name[16];
        snprintf(name, sizeof(name), "%d", r + 1);
        int y = r * ROW_H - u->sy, picked = r >= pr.r0 && r <= pr.r1;
        gfx_fill_rect(&numbers, 0, y, NUM_W, ROW_H, picked ? PICK_PALE : HEADS);
        gfx_fill_rect(&numbers, 0, y + ROW_H - 1, NUM_W, 1, GRID);
        draw_text(&numbers, (NUM_W - text_width(name, TEXT_SMALL)) / 2, y + (ROW_H - text_height(TEXT_SMALL)) / 2, name,
                  picked, picked ? PICK : DIM);
    }
    gfx_fill_rect(s, u->area.x, g.y - 1, u->area.w, 1, GRID);
    gfx_fill_rect(s, g.x - 1, u->area.y, 1, g.h + HEAD_H, GRID);
}

/* --- the bar -------------------------------------------------------------------------- */

struct gfx_rect sheet_ui_done_rect(const struct sheet_ui *u)
{
    struct gfx_rect b = sheet_ui_bar_rect(u);
    if (!u->typing)
        return (struct gfx_rect){ 0, 0, 0, 0 };
    return (struct gfx_rect){ b.x + b.w - KEY_D - 12, b.y + (BAR_H - KEY_D) / 2, KEY_D, KEY_D };
}

struct gfx_rect sheet_ui_cancel_rect(const struct sheet_ui *u)
{
    struct gfx_rect r = sheet_ui_done_rect(u);
    if (r.w)
        r.x -= KEY_D + 10;
    return r;
}

/* Where the words in the bar go. */
static struct gfx_rect words_rect(const struct sheet_ui *u)
{
    struct gfx_rect b = sheet_ui_bar_rect(u);
    int end = u->typing ? sheet_ui_cancel_rect(u).x - 12 : b.x + b.w - 16;
    return (struct gfx_rect){ b.x + NAME_W + 16, b.y + 10, end - (b.x + NAME_W + 16), BAR_H - 20 };
}

static int entry_bytes(const struct sheet_ui *u, char *out, int room)
{
    int n = 0;
    for (; n < u->n && n < room - 1; n++) {
        uint32_t c = u->entry[n];
        int b = c == '\n' || c == '\t' ? ' ' : text_byte(c);
        out[n] = b < 0 ? TEXT_MISSING[0] : (char)b;
    }
    out[n] = 0;
    return n;
}

static void bar_draw(struct sheet_ui *u, struct gfx_surface *s)
{
    const struct theme *t = T();
    struct gfx_rect b = sheet_ui_bar_rect(u), w = words_rect(u);
    gfx_fill_rect(s, b.x, b.y, b.w, b.h, t->headerbar_bg);
    gfx_fill_rect(s, b.x, b.y, b.w, 1, t->headerbar_border);
    int row = u->typing ? u->to_row : u->row, col = u->typing ? u->to_col : u->col;
    char name[24], letters[8];
    xl_column_name(col, letters);
    snprintf(name, sizeof(name), "%s%d", letters, row + 1);
    text_draw_fit(s, b.x + 16, b.y + (BAR_H - text_height(TEXT_BOLD)) / 2, name, NAME_W - 12, TEXT_BOLD, t->accent);
    gfx_fill_round_rect(s, w.x - 8, w.y, w.w + 16, w.h, 12, t->view_bg);
    struct gfx_surface sub = gfx_sub(s, w);
    int y = (w.h - text_height(TEXT_BODY)) / 2;
    if (u->typing) {
        static char text[SU_ENTRY_MAX + 1];
        entry_bytes(u, text, sizeof(text));
        int before = text_width_n(text, u->cursor, TEXT_BODY);
        if (before - u->entry_scroll > w.w - 6)
            u->entry_scroll = before - w.w + 6;
        if (before < u->entry_scroll)
            u->entry_scroll = before;
        if (text_width(text, TEXT_BODY) <= w.w - 6)
            u->entry_scroll = 0;
        text_draw(&sub, -u->entry_scroll, y, text, TEXT_BODY, t->fg);
        gfx_fill_rect(&sub, before - u->entry_scroll, y, 3, text_height(TEXT_BODY), t->accent);
        struct gfx_rect done = sheet_ui_done_rect(u), cancel = sheet_ui_cancel_rect(u);
        gfx_fill_round_rect(s, done.x, done.y, done.w, done.h, done.h / 2, t->accent_bg);
        int cx = done.x + done.w / 2, cy = done.y + done.h / 2;
        gfx_thick_line(s, cx - 15, cy, cx - 4, cy + 11, 5, t->accent_fg);
        gfx_thick_line(s, cx - 4, cy + 11, cx + 15, cy - 11, 5, t->accent_fg);
        gfx_fill_round_rect(s, cancel.x, cancel.y, cancel.w, cancel.h, cancel.h / 2, t->button_bg);
        cx = cancel.x + cancel.w / 2;
        gfx_thick_line(s, cx - 11, cy - 11, cx + 11, cy + 11, 5, t->fg);
        gfx_thick_line(s, cx + 11, cy - 11, cx - 11, cy + 11, 5, t->fg);
        return;
    }
    const struct xl_cell *c = xl_get(here(u), row, col);
    static char utf8[4096];
    char text[SHOWN_MAX];
    xl_entry(u->book, c, utf8, sizeof(utf8));
    display(utf8, text, sizeof(text));
    if (c && (c->flags & XL_CANT) && !c->was) {
        /* LiteSuite shows the answer the file had */
        int ys = (w.h - 2 * text_height(TEXT_SMALL)) / 2;
        text_draw_fit(&sub, 0, ys, text, w.w, TEXT_SMALL, t->fg);
        text_draw_fit(&sub, 0, ys + text_height(TEXT_SMALL), "Not worked out here: the file's answer.", w.w,
                      TEXT_SMALL, t->fg_dim);
    } else if (!text[0]) {
        text_draw_fit(&sub, 0, y, u->editing ? "Type to fill this cell" : "", w.w, TEXT_BODY, t->fg_dim);
    } else {
        text_draw_fit(&sub, 0, y, text, w.w, TEXT_BODY, t->fg);
    }
}

/* --- the tabs ------------------------------------------------------------------------- */

static int tab_width(const struct sheet_ui *u, int i)
{
    char text[64];
    display(u->book->sheet[i].name, text, sizeof(text));
    int w = text_width(text, TEXT_SMALL) + 48;
    return w < 120 ? 120 : w > 320 ? 320 : w;
}

struct gfx_rect sheet_ui_tab_rect(const struct sheet_ui *u, int sheet)
{
    struct gfx_rect t = tabs_rect(u);
    if (!t.h || sheet < 0 || sheet >= u->book->nsheet || u->book->sheet[sheet].hidden)
        return (struct gfx_rect){ 0, 0, 0, 0 };
    int x = t.x + 16 - u->tab_scroll;
    for (int i = 0; i < sheet; i++)
        if (!u->book->sheet[i].hidden)
            x += tab_width(u, i) + 12;
    return (struct gfx_rect){ x, t.y + 10, tab_width(u, sheet), TABS_H - 20 };
}

static void tabs_draw(const struct sheet_ui *u, struct gfx_surface *s)
{
    const struct theme *t = T();
    struct gfx_rect all = tabs_rect(u);
    if (!all.h)
        return;
    gfx_fill_rect(s, all.x, all.y, all.w, all.h, t->window_bg);
    for (int i = 0; i < u->book->nsheet; i++) {
        struct gfx_rect r = sheet_ui_tab_rect(u, i);
        if (!r.w || r.x >= all.x + all.w || r.x + r.w <= all.x)
            continue;
        int on = i == u->sheet;
        gfx_fill_round_rect(s, r.x, r.y, r.w, r.h, r.h / 2, on ? t->accent_bg : t->button_bg);
        char text[64];
        display(u->book->sheet[i].name, text, sizeof(text));
        int w = text_width(text, TEXT_SMALL);
        if (w > r.w - 32)
            w = r.w - 32;
        text_draw_fit(s, r.x + (r.w - w) / 2, r.y + (r.h - text_height(TEXT_SMALL)) / 2, text, w + 1, TEXT_SMALL,
                      on ? t->accent_fg : t->fg);
    }
}

void sheet_ui_draw(struct sheet_ui *u, struct gfx_surface *s)
{
    clamp_scroll(u);
    grid_draw(u, s);
    bar_draw(u, s);
    tabs_draw(u, s);
}

/* --- typing --------------------------------------------------------------------------- */

static int may_change(const struct sheet_ui *u)
{
    const struct xl_sheet *s = here(u);
    const struct xl_cell *c = xl_get(s, u->row, u->col);
    if (c && (c->flags & XL_LOCKED))
        return 0;
    for (int i = 0; i < s->nlock; i++) {
        const struct xl_range *r = &s->lock[i];
        if (u->row >= r->r0 && u->row <= r->r1 && u->col >= r->c0 && u->col <= r->c1)
            return 0;
    }
    return 1;
}

/* Starts typing into the picked cell, with what it says (keep) or from nothing. */
static int start(struct sheet_ui *u, int keep)
{
    if (!may_change(u)) {
        u->message = "LiteSuite can't change this cell.";
        return 0;
    }
    u->n = 0;
    if (keep) {
        static char utf8[4 * SU_ENTRY_MAX + 8];
        xl_entry(u->book, xl_get(here(u), u->row, u->col), utf8, sizeof(utf8));
        int len = (int)strlen(utf8);
        for (int i = 0; i < len;) {
            if (u->n == SU_ENTRY_MAX) {
                u->message = "That cell is too long to change here.";
                return 0;
            }
            uint32_t cp;
            i += text_utf8_next(utf8 + i, len - i, &cp);
            u->entry[u->n++] = cp;
        }
        if (len >= (int)sizeof(utf8) - 5) {
            u->message = "That cell is too long to change here.";
            return 0;
        }
    }
    u->typing = 1;
    u->to_sheet = u->sheet;
    u->to_row = u->row;
    u->to_col = u->col;
    u->cursor = u->n;
    u->entry_scroll = 0;
    u->pointed = -1;
    u->started_n = keep ? u->n : -1;
    if (keep)
        memcpy(u->started, u->entry, (size_t)u->n * sizeof(*u->entry));
    return 1;
}

static int altered(const struct sheet_ui *u)
{
    return u->typing && (u->started_n != u->n || memcmp(u->started, u->entry, (size_t)u->n * sizeof(*u->entry)));
}

int sheet_ui_dirty(const struct sheet_ui *u)
{
    return xl_dirty(u->book) || altered(u);
}

static void put(struct sheet_ui *u, uint32_t c)
{
    if (u->n >= SU_ENTRY_MAX) {
        u->message = "That's as much as a cell takes here.";
        return;
    }
    memmove(u->entry + u->cursor + 1, u->entry + u->cursor, (size_t)(u->n - u->cursor) * sizeof(*u->entry));
    u->entry[u->cursor++] = c;
    u->n++;
}

static void take_out(struct sheet_ui *u, int from, int to)
{
    memmove(u->entry + from, u->entry + to, (size_t)(u->n - to) * sizeof(*u->entry));
    u->n -= to - from;
    u->cursor = from;
}

void sheet_ui_type(struct sheet_ui *u, uint32_t c)
{
    if (!u->editing || (!u->typing && !start(u, 0)))
        return;
    u->pointed = -1;
    put(u, c);
}

void sheet_ui_insert(struct sheet_ui *u, const char *text)
{
    while (*text)
        sheet_ui_type(u, (uint8_t)*text++);
}

static void go_to(struct sheet_ui *u, int sheet)
{
    if (sheet == u->sheet)
        return;
    u->kept[u->sheet].row = u->row;
    u->kept[u->sheet].col = u->col;
    u->kept[u->sheet].sx = u->sx;
    u->kept[u->sheet].sy = u->sy;
    u->sheet = sheet;
    u->row = u->kept[sheet].row;
    u->col = u->kept[sheet].col;
    u->sx = u->kept[sheet].sx;
    u->sy = u->kept[sheet].sy;
    xl_anchor(here(u), &u->row, &u->col, 0);
}

int sheet_ui_commit(struct sheet_ui *u)
{
    if (!u->typing)
        return 1;
    if (!altered(u)) {
        sheet_ui_cancel(u);
        return 1;
    }
    static char utf8[4 * SU_ENTRY_MAX + 8];
    int n = 0;
    for (int i = 0; i < u->n; i++)
        n += text_utf8_put(u->entry[i], utf8 + n);
    utf8[n] = 0;
    int r = xl_set(u->book, u->to_sheet, u->to_row, u->to_col, utf8);
    if (r < 0) {
        u->message = r == XL_BAD_FORMULA ? "That formula isn't finished."
                   : r == XL_UNKNOWN ? "LiteSuite doesn't know that formula."
                   : r == XL_CIRCULAR ? "That formula would need its own answer."
                   : r == XL_CANT_CHANGE ? "LiteSuite can't change this cell."
                   : r == XL_TOO_MUCH ? "That's more than LiteSuite can hold."
                   : "There isn't enough memory.";
        return 0;
    }
    sheet_ui_cancel(u);
    return 1;
}

void sheet_ui_cancel(struct sheet_ui *u)
{
    if (!u->typing)
        return;
    u->typing = 0;
    u->pointed = -1;
    if (u->sheet != u->to_sheet) {      /* a formula took us to another sheet */
        go_to(u, u->to_sheet);
    }
    u->row = u->to_row;
    u->col = u->to_col;
}

/* The picked cell moves, stepping over merged blocks. */
static void move(struct sheet_ui *u, int down, int right)
{
    struct xl_range r;
    int row = u->row, col = u->col;
    xl_anchor(here(u), &row, &col, &r);
    int nr = down > 0 ? r.r1 + 1 : down < 0 ? r.r0 - 1 : u->row;
    int nc = right > 0 ? r.c1 + 1 : right < 0 ? r.c0 - 1 : u->col;
    while (nc >= 0 && nc < XL_MAX_COLS - 1 && right && !col_width(here(u), nc))
        nc += right;                    /* a hidden column */
    if (nr < 0 || nr >= XL_MAX_ROWS || nc < 0 || nc >= XL_MAX_COLS)
        return;
    xl_anchor(here(u), &nr, &nc, 0);
    u->row = nr;
    u->col = nc;
    sheet_ui_show(u);
}

int sheet_ui_key(struct sheet_ui *u, int key)
{
    if (!u->editing) {
        if (key == KEY_UP || key == KEY_DOWN)
            move(u, key == KEY_UP ? -1 : 1, 0);
        else if (key == KEY_LEFT || key == KEY_RIGHT)
            move(u, 0, key == KEY_LEFT ? -1 : 1);
        else if (key == KEY_PAGEUP || key == KEY_PAGEDOWN)
            sheet_ui_drag(u, 0, (key == KEY_PAGEUP ? 1 : -1) * (grid_rect(u).h - ROW_H));
        else
            return 0;
        return 1;
    }
    if (key == KEY_ENTER || key == KEY_TAB) {
        if (sheet_ui_commit(u))
            move(u, key == KEY_ENTER, key == KEY_TAB);
    } else if (key == KEY_BACKSPACE || key == KEY_DELETE) {
        if (!u->typing) {               /* empties the cell */
            if (start(u, 1)) {
                u->n = u->cursor = 0;
                sheet_ui_commit(u);
            }
        } else if (key == KEY_BACKSPACE ? u->cursor > 0 : u->cursor < u->n) {
            u->pointed = -1;
            int from = key == KEY_BACKSPACE ? u->cursor - 1 : u->cursor;
            take_out(u, from, from + 1);
        }
    } else if (key == KEY_LEFT || key == KEY_RIGHT) {
        if (u->typing) {
            u->pointed = -1;
            int to = u->cursor + (key == KEY_LEFT ? -1 : 1);
            u->cursor = to < 0 ? 0 : to > u->n ? u->n : to;
        } else {
            move(u, 0, key == KEY_LEFT ? -1 : 1);
        }
    } else if (key == KEY_HOME || key == KEY_END) {
        if (u->typing) {
            u->pointed = -1;
            u->cursor = key == KEY_HOME ? 0 : u->n;
        }
    } else if (key == KEY_UP || key == KEY_DOWN) {
        if (sheet_ui_commit(u))
            move(u, key == KEY_UP ? -1 : 1, 0);
    } else if (key == KEY_PAGEUP || key == KEY_PAGEDOWN) {
        sheet_ui_drag(u, 0, (key == KEY_PAGEUP ? 1 : -1) * (grid_rect(u).h - ROW_H));
    } else {
        return 0;
    }
    return 1;
}

static int number_in_cell(const struct sheet_ui *u, int row, int col)
{
    const struct xl_cell *c = row >= 0 && col >= 0 ? xl_get(here(u), row, col) : 0;
    return c && c->now.value.type == XL_NUMBER;
}

void sheet_ui_sum(struct sheet_ui *u)
{
    if (!u->editing)
        return;
    if (u->typing) {
        sheet_ui_insert(u, "SUM(");
        return;
    }
    int row = u->row, col = u->col;
    if (!start(u, 0))
        return;
    int r = row - 1;
    if (!number_in_cell(u, r, col) && number_in_cell(u, r - 1, col))
        r--;                            /* an empty line between is usual */
    int bottom = r;
    while (number_in_cell(u, r, col))
        r--;
    char text[48] = "=SUM(", a[8], b[8];
    if (r < bottom) {
        xl_column_name(col, a);
        snprintf(text, sizeof(text), "=SUM(%s%d:%s%d)", a, r + 2, a, bottom + 1);
    } else {
        int c = col - 1;
        while (number_in_cell(u, row, c))
            c--;
        if (c < col - 1) {
            xl_column_name(c + 1, a);
            xl_column_name(col - 1, b);
            snprintf(text, sizeof(text), "=SUM(%s%d:%s%d)", a, row + 1, b, row + 1);
        }
    }
    sheet_ui_insert(u, text);
}

void sheet_ui_history(struct sheet_ui *u, int redo)
{
    if (u->typing) {
        if (!redo)
            sheet_ui_cancel(u);         /* undo what's being typed */
        return;
    }
    int s, r, c;
    if (redo ? xl_redo(u->book, &s, &r, &c) : xl_undo(u->book, &s, &r, &c)) {
        go_to(u, s);
        u->row = r;
        u->col = c;
        sheet_ui_show(u);
    }
}

/* In a formula, where a cell's name could go next. */
static int wants_a_cell(const struct sheet_ui *u)
{
    if (!u->typing || !u->n || u->entry[0] != '=' || !u->cursor)
        return 0;
    int i = u->cursor;
    while (i > 1 && u->entry[i - 1] == ' ')
        i--;
    uint32_t c = u->entry[i - 1];
    return c < 128 && strchr("=+-*/(,:^&<>", (int)c) != 0;
}

/* The tapped cell's name into the formula; a second tap changes it. */
static void point_at(struct sheet_ui *u, int row, int col)
{
    if (u->pointed >= 0)
        take_out(u, u->pointed, u->cursor);
    int from = u->cursor;
    char name[200] = "", letters[8];
    size_t n = 0;
    int after_colon = from > 0 && u->entry[from - 1] == ':';
    if (u->sheet != u->to_sheet && !after_colon) {
        name[n++] = '\'';
        for (const char *p = here(u)->name; *p && n < sizeof(name) - 24; p++) {
            if (*p == '\'')
                name[n++] = '\'';
            name[n++] = *p;
        }
        name[n++] = '\'';
        name[n++] = '!';
    }
    xl_column_name(col, letters);
    snprintf(name + n, sizeof(name) - n, "%s%d", letters, row + 1);
    int len = (int)strlen(name);
    for (int i = 0; i < len;) {
        uint32_t cp;
        i += text_utf8_next(name + i, len - i, &cp);
        put(u, cp);
    }
    u->pointed = from;
}

/* --- touch ---------------------------------------------------------------------------- */

static int inside(struct gfx_rect r, int x, int y)
{
    return r.w && r.h && x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

void sheet_ui_tap(struct sheet_ui *u, int x, int y)
{
    if (inside(sheet_ui_done_rect(u), x, y)) {
        sheet_ui_commit(u);
        return;
    }
    if (inside(sheet_ui_cancel_rect(u), x, y)) {
        sheet_ui_cancel(u);
        return;
    }
    if (inside(sheet_ui_bar_rect(u), x, y)) {
        if (!u->editing || (!u->typing && !start(u, 1)))
            return;
        struct gfx_rect w = words_rect(u);
        static char text[SU_ENTRY_MAX + 1];
        entry_bytes(u, text, sizeof(text));
        if (u->keyboard)                /* a second tap puts the cursor there */
            u->cursor = text_index_at(text, TEXT_BODY, x - w.x + u->entry_scroll);
        u->keyboard = 1;
        u->pointed = -1;
        return;
    }
    if (inside(tabs_rect(u), x, y)) {
        for (int i = 0; i < u->book->nsheet; i++)
            if (inside(sheet_ui_tab_rect(u, i), x, y) && i != u->sheet) {
                int keep = u->typing && u->n && u->entry[0] == '=';
                if (!keep && !sheet_ui_commit(u))
                    return;
                go_to(u, i);
                u->pointed = -1;
                if (here(u)->has_drawing)
                    u->message = "Charts and pictures on this sheet aren't shown.";
            }
        return;
    }
    struct gfx_rect g = grid_rect(u);
    if (!inside(g, x, y))
        return;
    const struct xl_sheet *s = here(u);
    long px = x - g.x + u->sx, left = 0;
    int row = (y - g.y + u->sy) / ROW_H, col = 0, n = cols_there(u);
    while (col < n - 1 && left + col_width(s, col) <= px)
        left += col_width(s, col++);
    xl_anchor(s, &row, &col, 0);
    if (u->typing) {
        int own = u->sheet == u->to_sheet && row == u->to_row && col == u->to_col;
        if (own)
            return;
        if (wants_a_cell(u) || u->pointed >= 0) {
            point_at(u, row, col);
            u->row = row;
            u->col = col;
            return;
        }
        if (!sheet_ui_commit(u))
            return;
        if (u->sheet != u->to_sheet)
            return;
    }
    int again = row == u->row && col == u->col;
    u->row = row;
    u->col = col;
    if (u->editing) {
        u->keyboard = 1;
        if (again)
            start(u, 1);
    }
}

void sheet_ui_drag_start(struct sheet_ui *u, int x, int y)
{
    u->drag_tabs = inside(tabs_rect(u), x, y);
}

void sheet_ui_drag(struct sheet_ui *u, int dx, int dy)
{
    if (u->drag_tabs) {
        int all = 16;
        for (int i = 0; i < u->book->nsheet; i++)
            if (!u->book->sheet[i].hidden)
                all += tab_width(u, i) + 12;
        int most = all - u->area.w;
        u->tab_scroll -= dx;
        if (u->tab_scroll > most)
            u->tab_scroll = most;
        if (u->tab_scroll < 0)
            u->tab_scroll = 0;
        return;
    }
    u->sx -= dx;
    u->sy -= dy;
    clamp_scroll(u);
}

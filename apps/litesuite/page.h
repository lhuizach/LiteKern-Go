/* A Word document laid out to the screen's width, like a long page: line
 * breaks, lists, tables and pictures. Drawn on white "paper" in the document
 * faces (build/gen/docfont.c). No system calls. */
#ifndef LITESUITE_PAGE_H
#define LITESUITE_PAGE_H

#include "docx.h"
#include "dxedit.h"
#include "kernel/gfx.h"

#define PAGE_PAPER 0xffffffu

struct page_layout;

/* Lays `d` out `width` px wide; it must stay open as long as the layout. Pictures
 * are decoded here, which takes a while: `busy` (may be NULL) is called as it
 * goes. NULL without memory. */
struct page_layout *page_make(const struct docx *d, int width, void (*busy)(void));
int page_height(const struct page_layout *p);
/* Draws what shows in s when the layout's `scroll` is at its top. s isn't cleared. */
void page_draw(struct page_layout *p, struct gfx_surface *s, int scroll);
void page_free(struct page_layout *p);

/* --- for editing ----------------------------------------------------------- */

/* After a change to the document: `old` blocks of its body from `first` are now
 * `now`. Lays those out (and any whose list numbers moved). 0, or -1. */
int page_update(struct page_layout *p, int first, int old, int now);
/* Where the cursor goes, in the layout's own pixels. 0 if that place isn't shown. */
int page_cursor(const struct page_layout *p, int uid, int off, int *x, int *y, int *h);
/* The place nearest a point. 0 if there's no text there that could be changed. */
int page_hit(const struct page_layout *p, int x, int y, struct dx_pos *at);
/* One line up (way < 0) or down, keeping near x. 0 if there's none. */
int page_vertical(const struct page_layout *p, struct dx_pos from, int way, int x, struct dx_pos *to);
/* The ends of the line the place is on. */
void page_line_ends(const struct page_layout *p, struct dx_pos at, int *start, int *end);
/* Shades [from, to) of a paragraph, over what page_draw drew. */
void page_mark(const struct page_layout *p, struct gfx_surface *s, int scroll, int uid, int from, int to,
               uint32_t colour);

#endif

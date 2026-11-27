/* A Word document laid out to the screen's width, like a long page: line
 * breaks, lists, tables and pictures. Drawn on white "paper" in the document
 * faces (build/gen/docfont.c). No system calls. */
#ifndef LITESUITE_PAGE_H
#define LITESUITE_PAGE_H

#include "docx.h"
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

#endif

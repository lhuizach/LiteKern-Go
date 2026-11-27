/* LiteKern Go's one loading animation: a ring with a fading tail, going round.
 *
 * Apps don't draw it. They call k86_loading(1) when a wait starts and
 * k86_loading(0) when it's over (sdk/kern86.h), and the shell draws it over
 * the app's window, so it keeps moving while the app is busy. The shell's own
 * screens (the setup) call loader_draw() directly. */
#ifndef LKX_LOADER_H
#define LKX_LOADER_H

#include "kernel/gfx.h"

/* The ring: its middle at (cx, cy), outer radius r, `thick` px wide, turned to where it is at now_ms. */
void loader_draw(struct gfx_surface *s, int cx, int cy, int r, int thick, uint32_t colour, uint32_t now_ms);

#endif

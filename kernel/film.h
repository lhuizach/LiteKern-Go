/* LiteKern Go: the welcome film, played over the whole screen by the first-run setup (platform/film.c).
 * It's the same kind of file Gallery plays, made by tools/film/pack_avi.py: JPEG pictures and 16 bit mono
 * sound in an AVI. It lives at /extras/lkx-film.avi (on the PC: LKX_FILM=path). Without it there's no film. */
#ifndef LKX_KERNEL_FILM_H
#define LKX_KERNEL_FILM_H

#include "kernel/gfx.h"

/* Read the film. 0, or -1 if there's none or it can't be played. */
int film_open(void);
/* Play on into s (the screen), and present it. 1 while it plays; 0 once the last picture has been shown
 * (which is left in s), and the film is closed. */
int film_tick(struct gfx_surface *s);
void film_close(void);

#endif

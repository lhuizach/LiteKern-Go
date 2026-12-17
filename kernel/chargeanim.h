/* LiteKern Go: the charging picture. A cable plugged in shows, over everything, a ring
 * filling to the battery's level round a bolt, for a few seconds or until a tap. */
#ifndef LKX_CHARGEANIM_H
#define LKX_CHARGEANIM_H
#include <stdint.h>
#include "kernel/gfx.h"

void chargeanim_start(int percent, uint32_t now);
void chargeanim_stop(void);
int chargeanim_active(void);
/* 1 when the screen wants drawing again: a new frame, or the one that takes the picture away. */
int chargeanim_tick(uint32_t now);
/* The whole screen, onto s, which shows it from (ox, oy). */
void chargeanim_draw(struct gfx_surface *s, int ox, int oy, uint32_t now);

#endif

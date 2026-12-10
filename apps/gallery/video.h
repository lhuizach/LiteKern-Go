/* Gallery: videos. Camera records Motion JPEG in an AVI (apps/camera/mjpeg.c); this reads such a file whole,
 * finds its pictures and its sound, and plays them: the picture follows the clock, the sound is written to the
 * speaker as it goes. Only the kind Camera makes is understood (JPEG pictures, 16 bit mono PCM). */
#ifndef GALLERY_VIDEO_H
#define GALLERY_VIDEO_H

#include "kernel/gfx.h"
#include "sdk/kern86.h"

int video_named(const char *name);                  /* .avi */

/* A tile's picture from the first frame: size x size, the middle square, 0x00RRGGBB. 0, or -1. */
int video_thumb(int vol, const char *dir, const struct k86_dirent *e, uint32_t *out, int size);

/* Open for playing (shown paused at the start). 0, or -1 with *why for the user. */
int video_open(int vol, const char *dir, const struct k86_dirent *e, const char **why);
void video_close(void);

int video_playing(void);
void video_toggle(void);                            /* play or pause (from the end: from the start) */
void video_pause(void);
int video_audio_held(void);                        /* paused with the speaker still open (let go of it when not in front) */
/* Call often (the app's timer) while a video is open. 1 if what's on screen has to be redrawn. */
int video_tick(void);
/* Draw the frame fitted into r with its controls over it, and present r. */
void video_draw(struct gfx_surface *c, struct gfx_rect r);
/* A tap at (x, y) inside r (the same r as video_draw's): the bar seeks, anywhere else plays or pauses. */
void video_tap(struct gfx_rect r, int x, int y);

#endif

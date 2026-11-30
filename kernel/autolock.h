/* LiteKern Go: the auto-lock, in place of LiteKern X's screen saver.
 *
 * After no key or touch for a while (`make SCREENSAVER=<seconds>`, 300 by
 * default, 0 = never; Settings > Display > Auto-Lock), the phone does what a
 * press of Power does: it locks and the screen goes off. The old names stay
 * where they're saved or part of the apps' ABI (settings.txt's "screensaver"
 * line, SYS_SCREENSAVER_SET, DEFAULT_SCREENSAVER_S).
 *
 * It only counts while the screen is on. It never fires during the first-run
 * setup, and the cover screen (kernel/panicscreen.h) holds it off. */
#ifndef LKX_AUTOLOCK_H
#define LKX_AUTOLOCK_H

#include <stdint.h>

/* Every pass of the input loop: locks once the idle time is up. */
void autolock_poll(void);

/* Input arrived: the countdown starts again. */
void autolock_input(void);

/* How long without input before it locks, in seconds (0: never). Setting it
 * restarts the countdown. */
uint32_t autolock_timeout(void);
void autolock_set_timeout(uint32_t seconds);

#endif

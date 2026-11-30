/* LiteKern Go: following fingers on a touchscreen (platform/touch.c). */
#ifndef LKX_TOUCH_H
#define LKX_TOUCH_H

#include <stdint.h>

#define TOUCH_SLOTS 10

struct touch_slot {
    int id, pending_id, x, y;
    int at_x, at_y;     /* where the pointer last had it: x and y may be the next finger's */
    int fresh, gone, moved;
};

struct touch {
    struct touch_slot s[TOUCH_SLOTS];
    int slot;           /* the one the events are about */
    int active;         /* the one the pointer follows; -1 none */
};

/* down: the finger's on the glass at (x, y), in the device's units. */
typedef void (*touch_emit)(void *ctx, int x, int y, int down);

void touch_init(struct touch *t);
/* An ABS_MT_ event. */
void touch_abs(struct touch *t, int code, int value);
/* At SYN_REPORT: what those events mean for the pointer. */
void touch_sync(struct touch *t, touch_emit emit, void *ctx);
/* How many fingers are down, and where the pointer's finger (x1, y1) and one other (x2, y2) are, in the
 * device's units: what a pinch needs. The other is the newest finger that isn't the pointer's. */
int touch_fingers(const struct touch *t, int *x1, int *y1, int *x2, int *y2);

/* A double tap, from the pointer (screen pixels): two short taps close together in time and place.
 * Strict enough that a swipe, a long press, or one finger landing as another lifts isn't one.
 * Start with it zeroed. */
#define DTAP_TAP_MS     350     /* a tap: down no longer than this */
#define DTAP_SLOP       40      /* ... moving no further than this */
#define DTAP_GAP_MIN_MS 40      /* from the first lift to the second touch: sooner is two fingers at once */
#define DTAP_GAP_MS     400     /* ... and no later than this */
#define DTAP_NEAR       120     /* ... and no further from the first than this */
struct dtap {
    int down, spoilt, second, have_first;
    int x, y, first_x, first_y;
    uint32_t down_ms, first_up_ms;
};
/* Every pointer update. 1 when the second tap lifts. */
int dtap_feed(struct dtap *d, int x, int y, int down, uint32_t now_ms);

#endif

/* LiteKern Go: family controls, phase 1 (docs/FAMILY-PLAN.md): the screen time count.
 *
 * The shell counts, the Family app only shows. Once a second, while the screen is on and the phone
 * is unlocked (and the first-run setup isn't showing), one second is added to today's total and to
 * the app in front. An app in the background (music playing) isn't counted; with no app in front
 * (the home screen) only the total is.
 *
 * Time comes from the uptime clock, so a clock that is set wrong can't make the count bigger or
 * smaller; the date only says which day a second belongs to, and it never goes back: if the date
 * is earlier than the newest day on record, it stays on that day. The last 7 days are kept, in
 * /LiteKern/family/ on the data disk (usage.a and usage.b, written in turn, so a write cut off by a
 * power loss leaves the other whole). It's saved at least once a minute while there is something
 * new, and when the phone stops being in use. No app can read or write those files (kernel/
 * settings.h: settings_private); the report goes through SYS_FAMILY.
 *
 * Nothing here blocks anything. Test hooks: platform/familyhost.c (LKX_FAMILY_SPEED,
 * LKX_FAMILY_WALL). */
#ifndef LKX_FAMILY_H
#define LKX_FAMILY_H

#include <stdint.h>
#include "kernel/kern86_abi.h"
#include "kernel/rtc.h"

/* Every pass of the input loop. */
void family_poll(void);

/* SYS_FAMILY. 0. */
int family_report(struct k86_family *out);

/* The shell's own time, in ms, for counting: the uptime clock (platform/familyhost.c may scale it
 * for tests), and the local wall clock (0, or -1 with no clock). */
uint32_t family_host_ms(void);
int family_host_wall(struct rtc_time *t);

/* Days since 1970-01-01 of a date. */
int32_t family_days(int year, int month, int day);

#endif

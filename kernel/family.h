/* LiteKern Go: family controls (docs/FAMILY-PLAN.md): the screen time count and the date.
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
 * The limits are kernel/famrules.h's. Test hooks: platform/familyhost.c (LKX_FAMILY_SPEED,
 * LKX_FAMILY_WALL, LKX_FAMILY_COUNTER). */
#ifndef LKX_FAMILY_H
#define LKX_FAMILY_H

#include <stdint.h>
#include "kernel/kern86_abi.h"
#include "kernel/rtc.h"

/* Every pass of the input loop. */
void family_poll(void);

/* SYS_FAMILY. 0. */
int family_report(struct k86_family *out);

/* For the rules (kernel/famrules.h). The date and time here, in local seconds since 1970: the
 * wall clock's, or, while that has no date, worked out from the clock's counter; 0 if neither. */
int64_t family_now(void);
int32_t family_today_key(void);             /* the day the count is on, 0: none yet */
uint32_t family_today_total(void);          /* seconds */
uint32_t family_today_app(const char *name);

/* The clock's counter in seconds (the phone's RTC, which runs on while it is off): 0, or -1. */
int family_host_counter(uint64_t *seconds);

/* 1 once, when the owner has asked from outside (over ssh) for the parents' controls to be wiped:
 * a forgotten PIN, or a fault that locks the phone. */
int family_host_reset(void);

/* The shell's own time, in ms, for counting: the uptime clock (platform/familyhost.c may scale it
 * for tests), and the local wall clock (0, or -1 with no clock). */
uint32_t family_host_ms(void);
int family_host_wall(struct rtc_time *t);

/* The website rules, outwards (platform/familyhost.c). web: the plain copy of them that the browser
 * engine reads, written when it differs from what is there. dns: while on, names are looked up with a
 * family DNS service in place of the network's own; called every second, as the network's comes back
 * with each lease. filter: 1 if the engine on this system says it can carry out website rules. */
void family_host_web(const char *text);
void family_host_dns(int on);
int family_host_filter(void);

/* Days since 1970-01-01 of a date. */
int32_t family_days(int year, int month, int day);

#endif

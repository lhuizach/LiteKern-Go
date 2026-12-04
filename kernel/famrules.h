/* LiteKern Go: the family controls' rules (docs/FAMILY-PLAN.md, phase 2).
 *
 * The parents' limits: a daily screen time per weekday, a bedtime per weekday, a limit for one app
 * or for the games together, apps blocked or always allowed, "lock now" and bonus time. They're
 * kept in /LiteKern/family/ (rules.a and rules.b, in turn), with the parents' PIN as a salted
 * hash, and they belong to the phone, not to a user. This only decides; the shell (kernel/
 * desktop.c) closes apps and shows the "time's up" screen (kernel/famscreen.h), and the Family app
 * shows and edits through SYS_FAMILY_CTL, which asks for the PIN for every change. */
#ifndef LKX_FAMRULES_H
#define LKX_FAMRULES_H

#include <stdint.h>
#include "kernel/kern86_abi.h"

/* From family_poll(), once a counted second or more. secs: how many; in_use: the screen on,
 * unlocked, no setup; front: the app in front, or 0. */
void famrules_second(uint32_t secs, int in_use, const char *front);

int famrules_on(void);                      /* a PIN is set and the controls are switched on */
/* Why the whole phone is locked (K86_FAM_*), K86_FAM_FREE if it isn't. */
int famrules_phone(void);
/* Why this app may not run now, K86_FAM_FREE if it may. */
int famrules_app(const char *name);
/* The "time's up" screen's words for a reason; app may be 0 for the whole phone's. title and why:
 * 64 bytes each. */
void famrules_words(int reason, const char *app, char *title, char *why);
/* The apps the "time's up" screen offers: Clock, Family and the ones always allowed. */
int famrules_offered(const char *name);

/* "2 more minutes", on the "time's up" screen and without the PIN: once a day for the screen time,
 * once for the games together and once for each app with a limit of its own. Not for bedtime, lock
 * now or a blocked app. _more: 1 if it can still be had for this reason (app: the app's name, for
 * K86_FAM_APPTIME). _take_more: takes it; 0, or an error with nothing given. */
int famrules_more(int reason, const char *app);
int famrules_take_more(int reason, const char *app);

/* For the parents' phones (kernel/famlink.h). _ready: the rules are loaded. _remote: a change a
 * linked parent made, which needs no PIN here (the server only takes it from them): c->op is
 * K86_FAMCTL_SET_ON to _BONUS, or FAM_OP_RESET (the PIN and every rule go). _grant: more minutes in
 * answer to "ask for more time". _snapshot: the rules and how things stand. All: 0 or an error. */
#define FAM_OP_RESET 100
int famrules_ready(void);
int famrules_remote(const struct k86_family_ctl *c);
int famrules_grant(int reason, const char *app, int minutes);
void famrules_snapshot(struct k86_family_ctl *c);

/* SYS_FAMILY_CTL. 0, or -EPERM (the PIN, or none set), -EBUSY (too many wrong PINs: c->wait_s),
 * -EINVAL, or the disk's error. c comes back filled in either way. */
int famrules_ctl(struct k86_family_ctl *c);

#endif

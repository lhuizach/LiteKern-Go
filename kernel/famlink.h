/* LiteKern Go: the family controls' link to the parents' phones (docs/FAMILY-PLAN.md, phase 3).
 *
 * The server (server/family/schema.sql) is a mailbox. The phone reports how things stand, takes the
 * changes linked parents left there and carries them out through kernel/famrules.h, and passes on
 * "ask for more time". The shell does all of it, in platform/famlink.c; each call to the server is
 * made by a small program of its own (platform/tools/famnet.c), so a slow network never holds up the
 * screen. The phone's own secret for the server is in /LiteKern/family/ (link.a and link.b), which
 * no app can read. With no server address in the system (family.conf), all of this stays off. */
#ifndef LKX_FAMLINK_H
#define LKX_FAMLINK_H

#include "kernel/kern86_abi.h"

/* Every pass of the input loop. */
void famlink_poll(void);

/* The link's part of SYS_FAMILY_CTL's answer. authed: the parents' PIN was just checked; the
 * linking code and the parents' addresses are only given then. */
void famlink_fill(struct k86_family_ctl *c, int authed);

/* On the phone, behind the PIN: ask the server for a new linking code, or take every parent off.
 * 0 (the answer comes later), or -ENODEV: no server in this system. */
int famlink_code(void);
int famlink_unlink(void);

/* "Ask for more time", for the "time's up" screen. reason: K86_FAM_*; app: "" for the whole phone.
 * _state: K86_ASK_NO (no parent linked, or not a thing to ask for), _CAN, _SENDING, _SENT, _FAILED
 * (may be tried again). */
#define K86_ASK_NO      0
#define K86_ASK_CAN     1
#define K86_ASK_SENDING 2
#define K86_ASK_SENT    3
#define K86_ASK_FAILED  4
int famlink_ask_state(int reason, const char *app);
void famlink_ask(int reason, const char *app);

#endif

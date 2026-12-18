/* LiteKern X — the KERN86 app ABI (Phase 2 §5): what ring 3 apps and the
 * kernel agree on. Included by both the kernel and the app SDK (sdk/), so
 * it holds only numbers and plain structs.
 *
 * Calls: `int 0x80`, EAX = number, arguments in EBX, ECX, EDX, ESI, EDI,
 * result in EAX (a negative errno on failure). The kernel checks every
 * pointer an app passes. v1's apps called kernel functions directly through
 * a jump table, in ring 0; these run in ring 3, and a crash only ends the app.
 *
 * The table grows only as apps need it. */
#ifndef LKX_KERN86_ABI_H
#define LKX_KERN86_ABI_H

#include <stdint.h>
#include "kernel/input.h"

/* --- calls ------------------------------------------------------------------- */
#define SYS_EXIT            0   /* ebx: code. Doesn't return */
#define SYS_DEBUG_WRITE     1   /* ebx: text, ecx: length. Logs "user: <text>" */
#define SYS_UPTIME_MS       2
#define SYS_WINDOW_OPEN     3   /* ebx: struct k86_window * out. Maps the canvas (the window's
                                 * own pixels: draw, then SYS_WINDOW_PRESENT) */
#define SYS_WINDOW_PRESENT  4   /* ebx, ecx, edx, esi: x, y, w, h of the canvas to show */
#define SYS_WINDOW_HEADER   5   /* ebx: const struct k86_header *: title and buttons */
#define SYS_WAIT_EVENT      6   /* ebx: struct k86_event * out. Sleeps until one comes */
#define SYS_FONT            7   /* ebx: uint8_t[K86_FONT_BYTES] out: the 8x16 font */
#define SYS_FS_VOLUMES      8   /* ebx: struct k86_volume * out, ecx: max. Returns the count */
#define SYS_FS_LIST         9   /* ebx: volume, ecx: path, edx: struct k86_dirent * out,
                                 * esi: max. Returns the count (all of them: may be > max) */
#define SYS_FS_CREATE       10  /* ebx: volume, ecx: folder path, edx: name, esi: 1 = folder */
#define SYS_FS_RENAME       11  /* ebx: volume, ecx: folder path, edx: old name, esi: new name */
#define SYS_FS_DELETE       12  /* ebx: volume, ecx: folder path, edx: name (folders: all of it) */
#define SYS_THEME_GET       13  /* ebx: struct theme * out (kernel/theme.h): the current colours */
#define SYS_APPEARANCE      14  /* ebx: struct k86_appearance * out: settings and choices */
#define SYS_APPEARANCE_SET  15  /* ebx: style (0 dark, 1 light, -1 keep), ecx: accent (-1 keep),
                                 * edx: wallpaper name (NULL keep, "" none). Every app window
                                 * gets K86_EVENT_THEME */
#define SYS_WALLPAPER_THUMB 16  /* ebx: name, ecx: uint32_t * out, edx: w, esi: h (<= 256 x 384) */
#define SYS_FS_READ         17  /* ebx: volume, ecx: folder path, edx: name, esi: buffer,
                                 * edi: length (<= 32 MiB). Reads from the start; returns the
                                 * bytes read */
#define SYS_SCREENSAVER_SET 18  /* ebx: seconds without input before the auto-lock (it locks
                                 * and turns the screen off; 0 = never, at most 3600). The
                                 * name is from the screen saver it replaced; ecx = 1 (its
                                 * preview) is now -EINVAL */
#define SYS_TIMER_SET       20  /* ebx: milliseconds between K86_EVENT_TIMER events, 0 = off.
                                 * The app is woken when one is due; it never wakes sooner than
                                 * the kernel gets a turn (at least once a second) */
#define SYS_EC_READ         21  /* ebx: uint8_t[256] out: the embedded controller's RAM, read
                                 * only. -ENODEV if there is none */
#define SYS_FS_WRITE        22  /* ebx: volume, ecx: folder path, edx: name, esi: buffer,
                                 * edi: length (<= 32 MiB). Replaces the file's contents,
                                 * creating it if it isn't there; the old contents stay if
                                 * it fails */
#define SYS_MEMORY          23  /* ebx: how many bytes the app's memory at K86_HEAP should be
                                 * (rounded up to pages; at most K86_HEAP_MAX). Grows with
                                 * zeroed pages or shrinks, freeing them. 0, -ENOMEM or -EINVAL */
#define SYS_WALLPAPER_IMAGE 24  /* ebx: const uint32_t * 0x00RRGGBB pixels, ecx: width, edx:
                                 * height (each 1..4096), esi: stride in pixels, edi: where
                                 * (K86_WALLPAPER_*; 0 = the desktop). Shown scaled to fill
                                 * the screen (the middle kept), as the wallpaper "Custom";
                                 * kept for the next start */
#define SYS_LOCK            25  /* lock the screen now (kernel/lockscreen.h) */
#define SYS_LOCK_SETTINGS   26  /* ebx: struct k86_lock *, ecx: 0 = read it, 1 = change to it
                                 * (saved). An unknown wallpaper means the desktop's */
#define SYS_USERS           27  /* ebx: struct k86_users * out: everyone, and who's logged in */
#define SYS_USER_CHANGE     28  /* ebx: const struct k86_user_change *. Checked by the kernel:
                                 * adding, removing and making admins needs an admin; changing
                                 * someone else needs an admin; and if whoever's logged in has
                                 * a password, `auth` must be it. 0, -EPERM, -EACCES (a wrong
                                 * auth), -EINVAL, -EEXIST, -ENOSPC, -EBUSY (the last admin, or
                                 * you), saved at once */
#define SYS_HOME            29  /* ebx: char[K86_PATH_MAX] out: the logged-in user's home folder
                                 * ("/Users/Ann"; "/" with no accounts). Returns its volume */
#define SYS_HW_PROBE        19  /* ebx: struct k86_probe_item * out, ecx: max, edx: flags
                                 * (K86_PROBE_*). Lists the sensors and controls the kernel
                                 * can see on this machine; only ever reads. Returns the
                                 * count (all of them: may be > max) */

/* --- memory -------------------------------------------------------------------- */
#define K86_APP_BASE        0x80000000u     /* where an app's image is loaded */
#define K86_CANVAS          0xa0000000u     /* where SYS_WINDOW_OPEN maps the canvas */
#define K86_HEAP            0x90000000u     /* SYS_MEMORY's memory starts here... */
#define K86_HEAP_MAX        (128u * 1024 * 1024)   /* ...and can be this big */
#define K86_FONT_BYTES      (256 * 16)
#define K86_PATH_MAX        256             /* "/Documents/Work", NUL included */
#define K86_NAME_MAX        64

/* --- the .lkx file: this header, then the image loaded at K86_APP_BASE ----------- */
#define LKX_MAGIC           0x41584b4cu     /* "LKXA" */
#define LKX_VERSION         1

struct lkx_header {
    uint32_t magic, version;
    uint32_t image_size;    /* bytes after this header */
    uint32_t bss_size;      /* zeroed bytes mapped after the image */
    uint32_t entry;         /* virtual address */
    uint32_t reserved[3];
};

/* --- structures ----------------------------------------------------------------- */
struct k86_window {
    int32_t w, h;           /* the content area, in pixels (K86_EVENT_RESIZE changes them) */
    uint32_t *canvas;       /* 0x00RRGGBB, `stride` pixels a row (room for the largest size) */
    int32_t stride;
};

#define K86_MAX_BUTTONS 6
struct k86_header {
    char title[48];
    int32_t nbuttons;
    struct {
        int32_t side;       /* 0 left, 1 right, 2 a field: a wide box between the others that shows the
                             * title, left aligned (at most one; the Browser's address bar) */
        int32_t icon;       /* 0 text, 1 back, 2 add, 3 up, 4 forward, 5 reload, 6 stop, 7 home
                             * (kernel/wm.h's order) */
        int32_t id;
        char label[16];
        int32_t selected;   /* 1: shown as the current one (a tab: Settings' pages), 2: dimmed */
    } buttons[K86_MAX_BUTTONS];
};

/* Event types: the same values as kernel/wm.h's. */
#define K86_EVENT_KEY       0
#define K86_EVENT_CLICK     1
#define K86_EVENT_HEADER    2   /* id: a header button */
#define K86_EVENT_CLOSE     3   /* close now: the next SYS_WAIT_EVENT ends the app */
#define K86_EVENT_POINTER   4   /* x, y in the canvas, buttons held, changed */
#define K86_EVENT_THEME     5   /* the style or accent changed: redraw (the SDK has already
                                 * fetched the new theme) */
#define K86_EVENT_RESIZE    6   /* x, y: the canvas's new width and height: lay out, redraw */
#define K86_EVENT_TIMER     7   /* SYS_TIMER_SET's interval is up */
#define K86_EVENT_SCROLL    8   /* x, y in the canvas (the pointer); id: notches, > 0 down
                                 * (the content moves up), < 0 up */

#define K86_EVENT_OPEN      9   /* a file is waiting: SYS_TAKE_OPEN */

struct k86_event {
    int32_t type;
    int32_t x, y;
    uint8_t buttons, changed, pad[2];
    int32_t id;
    uint32_t time_ms;
    struct key_event key;
};

/* A file, as SYS_FS_READ names it. */
struct k86_open_request {
    int32_t volume;
    char dir[K86_PATH_MAX];
    char name[K86_NAME_MAX];
};

struct k86_volume {
    char name[40];
    int32_t supported, read_only;
    char why_not[24];
    uint32_t free_kib;
};

#define K86_MAX_ACCENTS 8
#define K86_MAX_WALLPAPERS 8
struct k86_appearance {
    int32_t style;          /* 0 dark, 1 light */
    int32_t accent;
    char wallpaper[32];     /* "" for the plain colour */
    int32_t naccents;
    struct {
        char name[12];
        uint32_t colour;
    } accents[K86_MAX_ACCENTS];
    int32_t nwallpapers;
    char wallpapers[K86_MAX_WALLPAPERS][32];
    int32_t screensaver_s;  /* seconds without input before the auto-lock; 0 = never */
};

/* The hardware probe (SYS_HW_PROBE): one line of its report each. */
#define K86_PROBE_EC_RAM    1   /* flag: also read the embedded controller's 256 bytes */

#define K86_PS_SUMMARY      0   /* sections */
#define K86_PS_CPU          1
#define K86_PS_FIRMWARE     2
#define K86_PS_ACPI         3
#define K86_PS_EC           4
#define K86_PS_EC_FIELDS    5
#define K86_PS_DISK         6
#define K86_PS_POWER        7
#define K86_PS_DEVICES      8
#define K86_PROBE_SECTIONS  9

#define K86_PROBE_INFO      0   /* statuses: a plain fact */
#define K86_PROBE_OK        1   /* there, and read */
#define K86_PROBE_PARTIAL   2   /* there, but not usable yet (the note says why) */
#define K86_PROBE_MISSING   3   /* not on this machine, or LiteKern X can't reach it */
#define K86_PROBE_ERROR     4   /* there, but reading it failed or gave nonsense */

struct k86_probe_item {
    uint8_t section, status, pad[2];
    char name[28];
    char value[56];
    char note[80];
};

#define K86_WALLPAPER_DESKTOP 1  /* SYS_WALLPAPER_IMAGE: for the desktop */
#define K86_WALLPAPER_LOCK    2  /* ... for the lock screen (both: 3) */

struct k86_lock {
    char wallpaper[32];         /* "desktop", "none", a wallpaper's name, or "Custom" (its own
                                 * picture: SYS_WALLPAPER_IMAGE with K86_WALLPAPER_LOCK) */
    int32_t clock24;            /* 1: 14:05; 0: 2:05 PM */
    int32_t on_wake;            /* unused (the auto-lock always locks) */
    int32_t has_picture;        /* read only: it has a picture of its own to show */
    int32_t clock_font;         /* 0..K86_CLOCK_FONTS - 1 */
    int32_t clock_style;        /* 0 one line, 1 stacked, 2 outline, 3 glass */
    int32_t clock_opacity;      /* 20-100, % */
    int32_t clock_stretch;      /* 100-250, % of its height */
    int32_t clock_x, clock_y;   /* its middle, % of the screen; clock_y -1: its usual place */
};
#define K86_CLOCK_FONTS     7

#define K86_USERS_MAX       8
#define K86_USER_NAME       21          /* 20 characters, NUL included */
#define K86_PASSWORD        64
struct k86_users {
    int32_t count;
    int32_t current;            /* the one logged in */
    struct {
        char name[K86_USER_NAME];
        uint8_t admin, has_password, pad[2];
        uint32_t colour;        /* the avatar's */
    } user[K86_USERS_MAX];
};

#define K86_USER_ADD        1   /* name, password ("": none), admin */
#define K86_USER_PASSWORD   2   /* user: index; password: the new one ("": none) */
#define K86_USER_RENAME     3   /* user, name */
#define K86_USER_ADMIN      4   /* user, admin: 1 or 0 */
#define K86_USER_REMOVE     5   /* user; admin: 1 = delete their home folder too */
struct k86_user_change {
    int32_t op;
    int32_t user;
    int32_t admin;
    char name[K86_USER_NAME];
    char password[K86_PASSWORD];
    char auth[K86_PASSWORD];    /* the logged-in user's own password, if they have one */
};

struct k86_dirent {
    char name[K86_NAME_MAX];
    uint32_t size;
    int32_t is_dir;
    uint16_t date, time;
};

/* --- networking (the Linux port's phase L5; kernel/net.h) ------------------------------------ *
 * The kernel version has no network hardware: SYS_NET_STATUS says so and the
 * others return -ENODEV. */
#define SYS_NET_STATUS      30  /* ebx: struct k86_net * out */
#define SYS_NET_SCAN        31  /* ebx: struct k86_wifi * out, ecx: max. Asks for a new scan and
                                 * returns what the last one found (all of them: may be > max) */
#define SYS_NET_JOIN        32  /* ebx: name (SSID), ecx: password ("": an open network).
                                 * Remembered, on the stick, for next time */
#define SYS_NET_FORGET      33  /* ebx: name: no longer remembered (and left, if joined) */

/* --- the machine (the Linux port's phase L4; kernel/machine.h) ------------------------------ *
 * The kernel version has no battery or brightness driver yet and keeps the
 * EeePC's clock as it is: SYS_MACHINE says so and the others return -ENODEV. */
#define SYS_MACHINE         34  /* ebx: struct k86_machine * out */
#define SYS_BRIGHTNESS_SET  35  /* ebx: the screen's brightness, 5-100 (%). Saved */
#define SYS_TIMEZONE_SET    36  /* ebx: the time zone, an index in kernel/timezones.h. Saved */
#define SYS_TOUCHPAD_SET    37  /* ebx: the touchpad's speed, 0-100 (50: the usual). Saved */
/* LiteKern Go: the phone's Back key (UI-PLAN.md). ebx: 1 = the app has something
 * for Back to close (a dialog, a page under its first, a folder's parent): Back
 * then comes to it as an Esc key press. 0 (how apps start): Back closes the app. */
#define SYS_WINDOW_BACK     38
/* LiteKern Go: ebx: K86_KEYBOARD_TEXT while the app has a text field open (or
 * K86_KEYBOARD_NUMBERS, for a PIN: it opens on its numbers), 0 when not: the
 * on-screen keyboard comes up (kernel/osk.h) and the window shrinks above it
 * (K86_EVENT_RESIZE). */
#define SYS_WINDOW_KEYBOARD 39
#define K86_KEYBOARD_TEXT    1
#define K86_KEYBOARD_NUMBERS 2
/* LiteKern Go: ebx: a title, ecx: a line of text (both NUL-terminated, cut to
 * K86_NOTE_TITLE / K86_NOTE_BODY). A notification from the app, in the quick
 * settings panel and the status bar until dismissed; tapping it opens the app.
 * Another with the same title replaces it. */
#define SYS_NOTIFY          40
#define K86_NOTE_TITLE      48
#define K86_NOTE_BODY       96
/* LiteKern Go's Task Manager. SYS_TASKS: ebx: struct k86_task * out, ecx:
 * how many fit, edx: struct k86_meminfo * out: the running apps (the
 * caller too, marked), and the phone's memory; returns how many apps.
 * SYS_TASK_STOP: ebx: an app's id (from SYS_TASKS): it's ended at once,
 * anything unsaved in it lost; -EINVAL for the caller itself, -ESRCH if
 * it's gone already. */
#define SYS_TASKS           42
#define SYS_TASK_STOP       43
/* SYS_TASK_ICON: ebx: an app's id, ecx: uint32_t * out (K86_ICON x K86_ICON
 * 0xAARRGGBB pixels): its home screen icon. -ENOENT if it has none. */
#define SYS_TASK_ICON       44
#define K86_ICON            112
/* LiteKern Go: ebx: an app's name. It opens, or comes to the front, once the
 * call has returned. -ENOENT if there's no such app. */
#define SYS_APP_OPEN        45
/* LiteKern Go: ebx: const struct k86_lock *, ecx: uint32_t * out, edx: w, esi: h: the
 * lock screen as it would look with those choices (nothing is changed). */
#define SYS_LOCK_PREVIEW    46
/* LiteKern Go: ebx: 1 = take the window's header bar away (its title and buttons: the app
 * gets the whole window below the status bar, K86_EVENT_RESIZE says the new size), 0 = give
 * it back. For games and other full-screen apps; the app then closes through Back or the
 * status bar. */
#define SYS_WINDOW_BARE     47
/* LiteKern Go: show the first-run setup now (kernel/setup.h), over everything; nothing is reset or lost
 * (it only sets the look again). Settings > Lock's Run Setup Again. */
#define SYS_SETUP_RUN       48
/* LiteKern Go: ebx: 1 = the app is waiting on something: the shell draws the loading ring
 * (kernel/loader.h) over the middle of its window, until ebx 0 or the app ends. */
#define SYS_LOADING         49
/* LiteKern Go: open a file in another app. SYS_OPEN_WITH: ebx: the app's name, ecx: const
 * struct k86_open_request *. The app opens, or comes to the front, once the call has
 * returned, and gets K86_EVENT_OPEN. -ENOENT if there's no such app. SYS_TAKE_OPEN: ebx:
 * struct k86_open_request * out: the file waiting for the caller, once (an app asks at its
 * start and on K86_EVENT_OPEN). -ENOENT if there is none. */
#define SYS_OPEN_WITH       50
#define SYS_TAKE_OPEN       51
/* LiteKern Go: ebx: 1 Wi-Fi on, 0 off (Settings' switch, as the control centre's tile).
 * Switching it on also ends airplane mode. -ENODEV with no Wi-Fi. */
#define SYS_NET_WIFI        52
/* LiteKern Go: the lights behind Back and Recents. ebx: 0 off, 1 always on, 2 on with a touch and
 * off 2 s later; -1 just asks. Returns the mode now (or -EINVAL). Saved. */
#define SYS_KEYLIGHT        53
/* LiteKern Go, family controls phase 1 (docs/FAMILY-PLAN.md): ebx: struct k86_family * out: how long
 * the phone has been in use (screen on, unlocked) today and over the last 7 days, and today per app.
 * The shell counts (kernel/family.c); this only reports. The files behind it, /LiteKern/family, are
 * closed to every app, so this call is the one way to the numbers. Returns 0. */
#define SYS_FAMILY          54
#define K86_FAMILY_DAYS     7
#define K86_FAMILY_APPS     32
struct k86_family_app {
    char name[32];
    uint32_t seconds;
};
struct k86_family {
    uint32_t today_s;                   /* the same as day_s[K86_FAMILY_DAYS - 1] */
    uint32_t day_s[K86_FAMILY_DAYS];    /* seconds: 6 days ago first, today last */
    uint8_t weekday[K86_FAMILY_DAYS];   /* of each: 0 = Sunday */
    int32_t counting;                   /* 1 once the shell has a date to count under */
    int32_t napps;
    struct k86_family_app app[K86_FAMILY_APPS];     /* today's, the most time first */
};
/* LiteKern Go, family controls phase 2: ebx: struct k86_family_ctl * in and out. op says what; every
 * change takes the parents' PIN, which the shell checks (the first SET_PIN needs none and switches the
 * controls on). It comes back filled with the rules and how things stand, whatever the answer: 0, or
 * -EPERM (wrong PIN, or none set), -EBUSY (too many wrong ones: wait_s), -EINVAL, -ENODEV (no data
 * disk). Times of day are minutes from midnight; limits are minutes, -1: none. */
#define SYS_FAMILY_CTL      55
/* LiteKern Go: icon packs (docs/ICON-PACKS-PLAN.md). ebx: struct k86_iconpack * in and out. GET fills the chosen
 * pack, which are there and which have a wallpaper; SET chooses pack `index` (0 Default, saved, as home edit mode
 * does); PREVIEW gives pack `index`'s icon `icon` in px (K86_ICON square, ARGB); WALLPAPER makes pack `index`'s
 * matching wallpaper the home screen's (saved). 0, or -ENOENT (not in this system), -EINVAL. */
#define SYS_ICONPACK        56
#define K86_ICONPACKS        5
#define K86_ICONPACK_GET       0
#define K86_ICONPACK_SET       1
#define K86_ICONPACK_PREVIEW   2
#define K86_ICONPACK_WALLPAPER 3
struct k86_iconpack {
    int32_t op, index;                  /* in */
    int32_t current;                    /* out: the chosen pack */
    uint32_t available, wallpaper;      /* out: bit i: pack i is there; it has a wallpaper */
    char title[K86_ICONPACKS][16];      /* out: "Default", "Aero", ... */
    char icon[24];                      /* PREVIEW, in: an icon's name (an app's kerns.json "icon") */
    uint32_t px[K86_ICON * K86_ICON];   /* PREVIEW, out */
};
#define K86_FAMCTL_GET       0
#define K86_FAMCTL_CHECK     1  /* only checks pin */
#define K86_FAMCTL_SET_PIN   2  /* new_pin: 6 to 12 digits */
#define K86_FAMCTL_SET_ON    3  /* a: 1 or 0; the rules are kept */
#define K86_FAMCTL_DAY_LIMIT 4  /* a: weekday (0 Sunday), -1 every day; b: minutes */
#define K86_FAMCTL_BEDTIME   5  /* a: weekday or -1; b: on; c: from; d: until (a morning, if before c) */
#define K86_FAMCTL_GAMES     6  /* a: minutes a day for the games together */
#define K86_FAMCTL_APP       7  /* app; a: K86_FAM_NORMAL, _BLOCKED or _ALWAYS; b: its minutes a day */
#define K86_FAMCTL_LOCK_NOW  8  /* a: 1 or 0 */
#define K86_FAMCTL_BONUS     9  /* a: minutes more (0: take it back); ends lock now */
#define K86_FAMCTL_LINK      10 /* a new code to link a parent's phone with (it comes later: code) */
#define K86_FAMCTL_UNLINK    11 /* takes every parent's phone off */
#define K86_FAMCTL_WEB_MODE  12 /* a: K86_FAM_WEB_*: which websites (phase 4) */
#define K86_FAMCTL_WEB_DNS   13 /* a: 1 or 0: block adult sites, with a family DNS service */
#define K86_FAMCTL_WEB_SITE  14 /* site; a: its list, K86_FAM_LIST_*; b: 1 add, 0 remove. It comes back
                                 * in site as it was kept ("https://www.Example.com/x": "example.com") */
#define K86_FAM_WEB_ALL      0  /* web_mode: no limits */
#define K86_FAM_WEB_BLOCK    1  /* not the sites on the block list */
#define K86_FAM_WEB_ONLY     2  /* only the sites on the allowed list */
#define K86_FAM_LIST_BLOCK   0
#define K86_FAM_LIST_ONLY    1
#define K86_FAM_SITES        40 /* a list */
#define K86_FAM_SITE_MAX     64
#define K86_FAM_PARENTS      4
#define K86_LINK_NONE        0  /* link: no family server in this system */
#define K86_LINK_OFF         1  /* no parent's phone linked */
#define K86_LINK_LINKED      2
#define K86_FAM_NORMAL       0  /* mode */
#define K86_FAM_BLOCKED      1
#define K86_FAM_ALWAYS       2
#define K86_FAM_FREE         0  /* locked, reason: why something may not be used */
#define K86_FAM_LOCKNOW      1
#define K86_FAM_BEDTIME      2
#define K86_FAM_DAILY        3
#define K86_FAM_BLOCK        4
#define K86_FAM_APPTIME      5
#define K86_FAM_GAMES        6
#define K86_FAM_NOFILTER     7  /* website rules are on and the browser engine can't carry them out */
struct k86_family_rule {
    char name[32];
    int32_t mode, limit_min;
    int32_t game;                       /* 1: one of the games */
    int32_t used_s;                     /* today */
    int32_t reason;                     /* K86_FAM_*: why it may not run now */
};
struct k86_family_ctl {
    int32_t op;
    char pin[16], new_pin[16];
    int32_t a, b, c, d;
    char app[32];
    char site[K86_FAM_SITE_MAX];
    /* filled in */
    int32_t has_pin, on, wait_s;
    int32_t locked;                     /* K86_FAM_*: why the whole phone is */
    int32_t left_s;                     /* until it is, -1: nothing set to lock it */
    int32_t date_known, weekday, minute;    /* weekday -1, minute -1: not known */
    int32_t day_limit[7], bed_on[7], bed_start[7], bed_end[7];
    int32_t games_limit, games_used_s, lock_now, bonus_s;
    uint32_t session;                   /* moves on when the phone is locked or goes dark */
    int32_t napps;
    struct k86_family_rule rules[K86_FAMILY_APPS];
    /* the parents' phones (kernel/famlink.h). code, code_s and parent: only with the right PIN */
    int32_t link, nparents;
    int32_t synced_s;                   /* since the server was last reached, -1: not since the start */
    int32_t link_error, link_busy;      /* the last call failed; one for a code or unlinking is going */
    int32_t code_s;                     /* how long the code is good for */
    char code[12];                      /* "" none */
    char parent[K86_FAM_PARENTS][48];   /* their sign-in addresses */
    /* website rules */
    int32_t web_mode, web_dns;
    int32_t web_filter;                 /* the browser engine on this system can carry them out */
    int32_t nsites[2];                  /* by K86_FAM_LIST_* */
    char sites[2][K86_FAM_SITES][K86_FAM_SITE_MAX];
};
#define K86_TASKS_MAX       16
#define K86_TASK_FRONT      1   /* flags: its window is the one in front */
#define K86_TASK_SELF       2   /* ... it's the one asking */
struct k86_task {
    char name[32];
    int32_t id;
    uint32_t flags;
    uint32_t memory_kib;        /* in RAM now */
    uint32_t cpu_permille;      /* of one core, since the last SYS_TASKS (or its start) */
    uint32_t seconds;           /* running this long */
};
struct k86_meminfo {
    uint32_t total_kib, available_kib;
    uint32_t shell_kib;         /* the shell itself (the home screen, the status bar...) */
};

/* LiteKern Go: ebx: struct k86_time * out: the local time (the time zone's),
 * as the status bar shows it. -ENODEV without a clock. */
#define SYS_TIME            41
struct k86_time {
    uint16_t year;              /* e.g. 2026 */
    uint8_t month, day;         /* 1-12, 1-31 */
    uint8_t hour, minute, second;
    uint8_t weekday;            /* 0 = Sunday */
};

#define K86_BATTERY_DISCHARGING 0
#define K86_BATTERY_CHARGING    1
#define K86_BATTERY_FULL        2       /* on the charger, not charging */
struct k86_machine {
    int32_t battery;            /* 0-100 (%); -1: no battery */
    int32_t charging;           /* K86_BATTERY_* */
    int32_t minutes;            /* until empty (discharging) or full (charging); -1: unknown */
    int32_t brightness;         /* 0-100 (%); -1: not adjustable here */
    int32_t timezone;           /* an index in kernel/timezones.h; -1: no time zones here */
    int32_t touchpad;           /* its speed, 0-100; -1: no touchpad (of ours) */
};

#define K86_SSID_MAX        33          /* 32 bytes and a NUL */
#define K86_WIFI_MAX        32
#define K86_NET_NONE        0   /* states: no such hardware */
#define K86_NET_OFF         1   /* Wi-Fi switched off (the radio switch, Fn+F2) / no cable */
#define K86_NET_DOWN        2   /* there, not connected */
#define K86_NET_CONNECTING  3   /* joining, or asking for an address */
#define K86_NET_UP          4   /* connected, with an address */
#define K86_NET_WRONG_KEY   5   /* Wi-Fi: the password was refused */
struct k86_net {
    int32_t wired;              /* K86_NET_*: the Ethernet port */
    int32_t wifi;               /* K86_NET_*: Wi-Fi */
    char ssid[K86_SSID_MAX];    /* the Wi-Fi network joined, or being joined */
    uint8_t signal;             /* its strength, 0-100 */
    uint8_t pad[2];
    char address[16];           /* "192.168.1.23": the address in use ("" none) */
};

struct k86_wifi {
    char ssid[K86_SSID_MAX];
    uint8_t signal;             /* 0-100 */
    uint8_t secure;             /* needs a password */
    uint8_t known;              /* remembered */
    uint8_t connected;
    uint8_t pad[3];
};

/* --- LiteConnekt (docs/LITECONNEKT-PLAN.md) ---------------------------------------------------- *
 * Only builds with LiteConnekt have it (-ENOSYS elsewhere), and only the
 * LiteConnekt app may call it (-EPERM): another app could otherwise pair a
 * device by itself. Files may too, for STATUS and SEND alone. 100: clear of the numbers LiteKern X and LiteKern Go
 * use differently. */
#define SYS_CONNEKT         100 /* ebx: struct k86_connekt * in and out */

#define K86_CONNEKT_STATUS      0   /* only how things stand */
#define K86_CONNEKT_ON          1
#define K86_CONNEKT_OFF         2
#define K86_CONNEKT_PAIR        3   /* the pairing screen is open: say so again at least every
                                     * 2 s, or it closes (so it closes with the app) */
#define K86_CONNEKT_PAIR_CLOSE  4
#define K86_CONNEKT_DIAL        5   /* pair with the device at `address` ("ip" or "ip:port") */
#define K86_CONNEKT_ACCEPT      6   /* the codes match: `id` and `code` as they were shown */
#define K86_CONNEKT_REJECT      7
#define K86_CONNEKT_FORGET      8   /* unpair the device `id` */
#define K86_CONNEKT_SHARE       13  /* the device `id`: files with it on (`serial` 1) or off (0).
                                     * Off: none goes, none is taken, and it's told so */
/* Those from ON to FORGET, and SHARE, need an admin (-EPERM).
 *
 * Files go to and come from a device only while the user who paired it is
 * logged in, with the screen unlocked. One transfer at a time. */
#define K86_CONNEKT_SEND        9   /* `file` in folder `folder` of disk `vol`, to the device `id`
                                     * (all zeros: the first that can take it). -ENODEV none
                                     * can, -EBUSY one is on its way, -EFBIG over 64 MB,
                                     * -EACCES not a file that may be shared */
#define K86_CONNEKT_TAKE        10  /* yes to the file offered as `serial` */
#define K86_CONNEKT_DECLINE     11  /* no to it */
#define K86_CONNEKT_CANCEL      12  /* give up the transfer `serial` */

enum { K86_CONNEKT_FILE_NONE, K86_CONNEKT_FILE_WAITING, K86_CONNEKT_FILE_SENDING,
       K86_CONNEKT_FILE_FINISHING, K86_CONNEKT_FILE_ASKING, K86_CONNEKT_FILE_RECEIVING,
       K86_CONNEKT_FILE_DONE, K86_CONNEKT_FILE_FAILED };

#define K86_CONNEKT_ID          32
#define K86_CONNEKT_DEVICES     8
#define K86_CONNEKT_ADDRESS     52

enum { K86_CONNEKT_PAIR_NONE, K86_CONNEKT_PAIR_CONNECTING, K86_CONNEKT_PAIR_CODE,
       K86_CONNEKT_PAIR_WAITING, K86_CONNEKT_PAIR_DONE, K86_CONNEKT_PAIR_FAILED };

struct k86_connekt_device {
    uint8_t id[K86_CONNEKT_ID];
    char name[32];
    char address[K86_CONNEKT_ADDRESS];  /* "ip:port" */
    uint8_t phone, connected, locked, charging;     /* charging: K86_BATTERY_* */
    uint8_t mine;                       /* paired by whoever's logged in */
    uint8_t files;                      /* a file can be sent to it now */
    uint8_t unowned;                    /* paired before pairings had an owner */
    uint8_t shared;                     /* its user has files with it switched on (the default) */
    int32_t battery;                    /* 0-100; -1: unknown or none */
};

struct k86_connekt {
    int32_t op;
    uint8_t id[K86_CONNEKT_ID];         /* in: ACCEPT, FORGET */
    char code[8];                       /* in: ACCEPT. back: the code to compare */
    char address[K86_CONNEKT_ADDRESS];  /* in: DIAL */
    uint32_t serial;                    /* in: TAKE, DECLINE, CANCEL */
    int32_t vol;                        /* in: SEND, with the next two */
    char folder[256];                   /* K86_PATH_MAX */
    char file[64];                      /* K86_NAME_MAX */
    /* back: */
    int32_t available;                  /* lkx-connektd is there */
    int32_t enabled, may_change, listening;
    char name[32];                      /* this computer's */
    char own_address[K86_CONNEKT_ADDRESS];  /* "ip:port", for typing on the other device */
    int32_t pair_state;                 /* K86_CONNEKT_PAIR_* */
    uint8_t pair_id[K86_CONNEKT_ID];
    char pair_name[32];
    char pair_message[80];              /* why it failed */
    int32_t nfound;                     /* seen with their pairing screen open */
    struct k86_connekt_device found[K86_CONNEKT_DEVICES];
    int32_t ndevices;                   /* the paired ones */
    struct k86_connekt_device devices[K86_CONNEKT_DEVICES];
    /* The one file on its way, or how the last one ended: */
    int32_t file_state;                 /* K86_CONNEKT_FILE_* */
    int32_t file_incoming;              /* 1: coming here */
    uint32_t file_serial, file_size, file_moved;
    char file_name[64];                 /* once saved here, the name it was saved as */
    char file_device[32];
    char file_message[96];              /* DONE or FAILED: what to tell the user */
};

#endif

/* LiteKern X — the shell: what shows after boot (Phase 2; windows and the
 * new dock in Phase 3 §6).
 *
 *   - the top bar, always: Home (shows the desktop: minimises every window)
 *     and the focused app's name on the left, the day, date and time in the
 *     middle, a power menu (Restart; Shut Down, through ACPI: kernel/acpi.h) on
 *     the right
 *   - the wallpaper, with the apps' windows floating over it (kernel/wm.h)
 *   - the dock: the favourite apps (pinned), then a line and any other app
 *     that's open, then Show Apps (the app menu: a grid of every app). A dot
 *     under an app says it's open: grey when minimised, white when on screen,
 *     a long pill for the focused one. While a maximised window is in front
 *     the dock hides; pushing the pointer against the bottom edge brings it
 *     back until the pointer leaves it.
 *
 * Everything moves on springs, so it overshoots a little and settles: the
 * dock's icons sliding and popping in and out, its dots, the dock rising.
 * Windows grow out of the icon that opened them, shrink into the dock when
 * minimised and back out when restored, and fade away when closed.
 *
 * The shell is also the compositor: shell_damage() marks part of the screen
 * changed and shell_flush() redraws those parts from the bottom up
 * (wallpaper, windows, dock, top bar, menus) and shows them. */
#ifndef LKX_DESKTOP_H
#define LKX_DESKTOP_H

#include <stdint.h>
#include "kernel/gfx.h"
#include "kernel/input.h"

struct app;
struct wm_window;

/* After boot: the apps, the clock and the wallpaper, then the desktop. */
void desktop_start(void);

/* Which apps are on the home screen, in the dock, in order, or off it: "Files|d;Clock|g;Log|h"
 * (d dock, g grid, h hidden). Kept in settings.txt; "" is the first layout. */
void desktop_layout_set(const char *text);
/* The home screen's looks: the icons' shape and size, the app names, the number of pages: "1 100 1 2". */
void desktop_style_set(const char *text);
int desktop_style_text(char *out, int max);
int desktop_layout_text(char *out, int max);

/* 1 once desktop_start() has finished. */
int desktop_started(void);

/* What a press of Power does: lock and turn the screen off (kernel/autolock.h calls it too). */
void desktop_lock_screen_off(void);

/* The status bar's battery (icon and "87%") for the lock screen: where it goes with its right edge at
 * `right`, and drawing it into s, which shows the screen from (ox, oy). bg: what's behind the icon. */
struct k86_machine;
struct gfx_rect desktop_battery_rect(int percent, int right);
void desktop_battery_draw(struct gfx_surface *s, int ox, int oy, struct gfx_rect r, const struct k86_machine *m,
                          uint32_t bg);

/* Something else owns the whole screen (the lock screen, 1): the shell
 * stops drawing, keeping track of what changed. 0 hands the screen back:
 * everything is redrawn, the pointer included. */
void desktop_cover(int on);
/* The wallpaper, frosted: what glass over it shows (0 if there's no memory). */
struct gfx_surface;

/* Uncover, and compose the whole desktop into the screen's back buffer
 * without showing it (the lock screen's unlock animation reveals it). */
void desktop_render_quiet(void);
/* Log out: every window asked to close, its app given up to 3 s to end
 * (and save). Returns how many windows are still open. */
int desktop_log_out(void);

/* The theme or wallpaper changed: redraw everything. */
void desktop_redraw_all(void);     /* draw the whole screen again */
void desktop_refresh(void);
/* Icon packs (kernel/iconpack.h): choose pack i, as home edit mode does (saved); use its matching wallpaper. */
int desktop_iconpack(int i);
int desktop_iconpack_wallpaper(int i);
/* LiteKern Go: an app's notification (SYS_NOTIFY; owner: its struct app). */
/* LiteKern Go: open an app by name at the next tick (an app's request: it's
 * waiting on the call, and opening animates). -1 if there's no such app. */
int desktop_open_later(const char *name);
/* SYS_OPEN_WITH: the same, with a file for it. SYS_TAKE_OPEN: app `owner`'s waiting file
 * into *out, once. Both: 0, or -1 (no such app; nothing waiting). */
struct k86_open_request;
int desktop_open_with(const char *name, const struct k86_open_request *r);
int desktop_take_open(const void *owner, struct k86_open_request *out);
void desktop_notify(const void *owner, const char *title, const char *body);
/* The notifications, newest first, for the lock screen (titles only). */
int desktop_note_count(void);
const char *desktop_note_title(int i);
const char *desktop_note_app(int i);    /* the app's name; "" if it has gone */
/* Its app's icon, size x size, at (x, y) on s. */
void desktop_note_icon(int i, struct gfx_surface *s, int x, int y, int size);

/* Pointer input, every packet: the shell's (top bar, menus, dock, app menu)
 * or passed on to the windows. */
void desktop_input_mouse(int x, int y, uint8_t buttons);
/* The wheel (kernel/input.h's mouse_event.wheel): to the window under the pointer. */
void desktop_input_scroll(int x, int y, int notches);

/* Keys the shell takes (Esc closes the power menu or the app menu). 1 if
 * taken. */
int desktop_input_key(const struct key_event *k);

/* Call often: the clock (once a second, rtc0's tick) and the dock's
 * animations. */
void desktop_tick(void);
/* 1 while something is animating: the input loop mustn't sleep. */
int desktop_busy(void);
/* 1 while the loading ring is on show (kernel/loader.h): the loop wakes for each of its frames. */
int desktop_loading(void);

/* Hand the kernel apps' window events (Log's) to them; a window no app owns
 * (the self-tests open one) has its events logged. */
void desktop_handle_events(void);

/* The family controls (kernel/famrules.h). 1 while the "time's up" screen shows: looking at it
 * isn't counted as use. And a warning that time is running out: a pop-up and a notification. */
int desktop_family_screen(void);
void desktop_family_redraw(void);   /* something the "time's up" screen shows has changed */
void desktop_family_warn(const char *line);

/* A ring 3 app ended (kernel/lkx.c): its window closes. */
void desktop_app_ended(const struct app *a, struct wm_window *w);

#endif

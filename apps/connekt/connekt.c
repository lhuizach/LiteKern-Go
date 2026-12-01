/* LiteKern Go — LiteConnekt, the app (docs/LITECONNEKT-PLAN.md): turn it on,
 * pair a computer by comparing a code, and see what's connected. The shell
 * does the work and decides (SYS_CONNEKT); this only shows and asks.
 *
 * Made for fingers: big cards and buttons, its own bar along the top, Back
 * goes back one screen. Whatever is connected has a green card at the top.
 * A tap on a card chooses it: then its Files switch and Forget appear.
 *
 * A file another device offers comes as a notification: opening it brings
 * the offer here, Save or Decline. Save counts for nothing for the first
 * moment, so a tap meant for something else can't say it.
 *
 * What it shows is logged ("user: connekt: ...") for the tests, never the
 * code's answer. */
#include "kernel/errno.h"
#include "kernel/gfx.h"
#include "kernel/input.h"
#include "kernel/string.h"
#include "kernel/text.h"
#include "kernel/theme.h"
#include "kernel/widget.h"
#include "sdk/kern86.h"

#define BAR_H       96
#define MARGIN      32
#define BTN_H       88
#define CARD_H      132
#define CARD_GAP    16
#define REFRESH_MS  500
#define GUARD_MS    1200
#define GREEN       0x2ec27eu

enum screen { S_UNAVAILABLE, S_OFF, S_HOME, S_PAIR, S_CODE, S_WAIT, S_RESULT, S_OFFER, S_FORGET };
enum { B_NONE = -1 };

struct tbutton {
    struct gfx_rect r;
    const char *label;
    int suggested, destructive, disabled;
};

static struct k86_window win;
static struct gfx_surface canvas;
static struct k86_connekt now;
static int pairing, forgetting;
static enum screen screen, logged = (enum screen)-1;
static int logged_paired = -1;
static struct tbutton buttons[4];
static int nbuttons, held = B_NONE, back_held;
static int order[K86_CONNEKT_DEVICES], scroll_y;
static uint8_t chosen_id[K86_CONNEKT_ID];
static int has_chosen;
static char note[96], details[K86_CONNEKT_DEVICES][96];
static uint32_t offer_since, offer_serial, told_serial;
static int file_shown;
static char logged_cards[96];

static void copy(char *dst, const char *src, int size)
{
    int n = 0;
    for (; src[n] && n < size - 1; n++)
        dst[n] = src[n];
    dst[n] = '\0';
}

static void append(char *dst, const char *src, int size)
{
    int n = (int)strlen(dst);
    copy(dst + n, src, size - n);
}

static void append_number(char *dst, int v, int size)
{
    char digits[12], text[12];
    int n = 0;
    do
        digits[n++] = (char)('0' + v % 10);
    while ((v /= 10) && n < 11);
    for (int i = 0; i < n; i++)
        text[i] = digits[n - 1 - i];
    text[n] = '\0';
    append(dst, text, size);
}

/* --- the devices ------------------------------------------------------------------------------- */

static void about(char *s, int size, const struct k86_connekt_device *d)
{
    copy(s, d->phone ? "Phone" : "Computer", size);
    if (d->battery >= 0) {
        append(s, ", battery ", size);
        append_number(s, d->battery, size);
        append(s, "%", size);
        if (d->charging == K86_BATTERY_CHARGING)
            append(s, ", charging", size);
    }
    if (d->locked)
        append(s, ", locked", size);
    if (d->connected && d->unowned)
        append(s, ". Pair it again to send files", size);
    else if (d->connected && !d->mine)
        append(s, ". Paired by another user: no files", size);
    else if (d->mine && !d->shared)
        append(s, ". Files are off", size);
}

/* Connected ones first, then the rest. */
static void sort_devices(void)
{
    int n = 0;
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < now.ndevices; i++)
            if ((!now.devices[i].connected) == pass)
                order[n++] = i;
}

static int chosen_place(void)
{
    for (int i = 0; has_chosen && i < now.ndevices; i++)
        if (!memcmp(now.devices[order[i]].id, chosen_id, sizeof(chosen_id)))
            return i;
    return -1;
}

static const struct k86_connekt_device *chosen_device(void)
{
    int p = chosen_place();
    return p < 0 ? 0 : &now.devices[order[p]];
}

/* --- what to show ------------------------------------------------------------------------------ */

static enum screen which(void)
{
    if (!now.available)
        return S_UNAVAILABLE;
    if (!now.enabled)
        return S_OFF;
    if (now.file_state == K86_CONNEKT_FILE_ASKING)
        return S_OFFER;
    if (!pairing)
        return forgetting && chosen_device() ? S_FORGET : S_HOME;
    switch (now.pair_state) {
    case K86_CONNEKT_PAIR_CODE:    return S_CODE;
    case K86_CONNEKT_PAIR_WAITING: return S_WAIT;
    case K86_CONNEKT_PAIR_DONE:
    case K86_CONNEKT_PAIR_FAILED:  return S_RESULT;
    default:                       return S_PAIR;
    }
}

static int file_moving(void)
{
    return now.file_state == K86_CONNEKT_FILE_WAITING || now.file_state == K86_CONNEKT_FILE_SENDING ||
           now.file_state == K86_CONNEKT_FILE_FINISHING || now.file_state == K86_CONNEKT_FILE_RECEIVING;
}

static void button(const char *label, int suggested, int destructive)
{
    buttons[nbuttons++] = (struct tbutton){ .label = label, .suggested = suggested, .destructive = destructive };
}

/* Buttons stack up from the bottom edge. */
static void layout(void)
{
    int w = canvas.w - 2 * MARGIN, y = canvas.h - MARGIN;
    for (int i = nbuttons - 1; i >= 0; i--) {
        y -= BTN_H;
        buttons[i].r = (struct gfx_rect){ MARGIN, y, w, BTN_H };
        y -= 16;
    }
}

static int list_top(void)
{
    return BAR_H + (screen == S_HOME ? 16 : 120);
}

static int list_bottom(void)
{
    return (nbuttons ? buttons[0].r.y : canvas.h) - (screen == S_HOME ? 60 : 16);
}

static int rows(void)
{
    return screen == S_PAIR ? now.nfound : screen == S_HOME ? now.ndevices : 0;
}

static int rows_h(void)
{
    return rows() * (CARD_H + CARD_GAP);
}

static void clamp_scroll(void)
{
    int most = rows_h() - (list_bottom() - list_top());
    if (scroll_y > most)
        scroll_y = most;
    if (scroll_y < 0)
        scroll_y = 0;
}

static void arrange(void)
{
    enum screen s = which();
    const struct k86_connekt_device *d = chosen_device();
    int shown = nbuttons;
    int same = s == screen && nbuttons && (s != S_OFFER || now.file_serial == offer_serial) &&
               (s != S_HOME || nbuttons == 1 + 2 * (d != 0) + file_moving()) && !(s == S_HOME && d && shown < 3);
    screen = s;
    file_shown = now.file_state != K86_CONNEKT_FILE_NONE;
    sort_devices();
    if (screen != S_HOME && screen != S_FORGET)
        has_chosen = 0;
    if (screen == S_HOME && chosen_place() < 0)
        has_chosen = 0;
    d = chosen_device();
    if (!same || screen == S_HOME) {
        if (!same)
            scroll_y = 0;
        nbuttons = 0;
        switch (screen) {
        case S_OFF:
            button("Turn On", 1, 0);
            break;
        case S_HOME:
            if (d) {
                button(d->shared ? "Turn Files Off" : "Turn Files On", 0, 0);
                button("Forget", 0, 1);
            }
            button("Pair a Device", !d, 0);
            if (file_moving())
                button("Cancel Transfer", 0, 0);
            break;
        case S_OFFER:
            button("Save", 1, 0);
            button("Decline", 0, 0);
            if (!same) {
                offer_since = k86_uptime_ms();
                offer_serial = now.file_serial;
                k86_logf("connekt: offer %s from %s, %u bytes", now.file_name, now.file_device, now.file_size);
            }
            break;
        case S_FORGET:
            button("Forget", 0, 1);
            button("Keep It", 1, 0);
            break;
        case S_PAIR:
            break;
        case S_CODE:
            button("They Match", 1, 0);
            button("They Don't Match", 0, 0);
            break;
        case S_WAIT:
            button("Cancel", 0, 0);
            break;
        case S_RESULT:
            button("Done", 1, 0);
            if (now.pair_state == K86_CONNEKT_PAIR_FAILED)
                button("Try Again", 0, 0);
            break;
        default:
            break;
        }
    }
    if (screen == S_HOME || screen == S_OFF)
        for (int i = 0; i < nbuttons; i++)
            buttons[i].disabled = !now.may_change && strcmp(buttons[i].label, "Cancel Transfer");
    layout();
    clamp_scroll();
    if (screen != logged || now.ndevices != logged_paired) {
        static const char *const name[] = { "unavailable", "off", "home", "pair", "code", "waiting", "result",
                                             "offer", "forget" };
        k86_logf("connekt: screen %s, %d paired, may change %d", name[screen], now.ndevices, now.may_change);
        if (screen == S_RESULT)
            k86_logf("connekt: %s", now.pair_state == K86_CONNEKT_PAIR_DONE ? "paired" : now.pair_message);
        logged = screen;
        logged_paired = now.ndevices;
    }
    char names[sizeof(logged_cards)] = "";
    for (int i = 0; screen == S_HOME && i < now.ndevices && now.devices[order[i]].connected; i++) {
        if (names[0])
            append(names, ", ", sizeof(names));
        append(names, now.devices[order[i]].name, sizeof(names));
    }
    if ((now.file_state == K86_CONNEKT_FILE_DONE || now.file_state == K86_CONNEKT_FILE_FAILED) &&
        now.file_serial != told_serial) {
        told_serial = now.file_serial;
        k86_logf("connekt: file %s: %s", now.file_name, now.file_message);
    }
    if (screen == S_HOME && strcmp(names, logged_cards)) {
        k86_logf("connekt: cards: %s", names[0] ? names : "none");
        copy(logged_cards, names, sizeof(logged_cards));
    }
}

/* --- drawing ----------------------------------------------------------------------------------- */

static struct gfx_rect back_rect(void)
{
    return (struct gfx_rect){ MARGIN - 8, (BAR_H - 64) / 2, 64, 64 };
}

static int can_go_back(void)
{
    return screen == S_PAIR || screen == S_CODE || screen == S_WAIT || screen == S_RESULT || screen == S_FORGET ||
           (screen == S_HOME && has_chosen);
}

static void draw_bar(const char *title)
{
    const struct theme *t = theme_get();
    int x = MARGIN;
    if (can_go_back()) {
        struct gfx_rect b = back_rect();
        int cx = b.x + b.w / 2, cy = b.y + b.h / 2;
        gfx_fill_round_rect(&canvas, b.x, b.y, b.w, b.h, b.w / 2, back_held ? t->button_active : t->button_bg);
        gfx_thick_line(&canvas, cx + 5, cy - 12, cx - 7, cy, 5, t->fg);
        gfx_thick_line(&canvas, cx - 7, cy, cx + 5, cy + 12, 5, t->fg);
        x = b.x + b.w + 20;
    }
    text_draw_fit(&canvas, x, (BAR_H - text_height(TEXT_HEADING)) / 2, title, canvas.w - x - MARGIN, TEXT_HEADING,
                  t->fg);
}

static void draw_button(int i)
{
    const struct theme *t = theme_get();
    const struct tbutton *b = &buttons[i];
    uint32_t bg = b->suggested ? t->accent_bg : b->destructive ? t->destructive_bg : t->button_bg;
    uint32_t fg = b->suggested ? t->accent_fg : b->destructive ? t->destructive : t->fg;
    if (held == i)
        bg = gfx_mix(bg, t->ink, 20);
    if (b->disabled)
        bg = gfx_mix(bg, t->window_bg, 50), fg = t->fg_dim;
    gfx_fill_round_rect(&canvas, b->r.x, b->r.y, b->r.w, b->r.h, 18, bg);
    text_draw(&canvas, b->r.x + (b->r.w - text_width(b->label, TEXT_BOLD)) / 2,
              b->r.y + (b->r.h - text_height(TEXT_BOLD)) / 2, b->label, TEXT_BOLD, fg);
}

static void card_frame(int x, int y, int w, int h, uint32_t edge, int thick, uint32_t fill)
{
    gfx_fill_round_rect(&canvas, x, y, w, h, 20, edge);
    gfx_fill_round_rect(&canvas, x + thick, y + thick, w - 2 * thick, h - 2 * thick, 20 - thick, fill);
}

/* Draw a card; the list scrolls, so it's clipped to the list's own area by hand. */
static void draw_card_at(int y, const struct k86_connekt_device *d, int selected, const char *second)
{
    const struct theme *t = theme_get();
    int w = canvas.w - 2 * MARGIN;
    uint32_t edge = d->connected ? GREEN : t->border;
    card_frame(MARGIN, y, w, CARD_H, selected ? t->accent_bg : edge, selected ? 5 : 3,
               d->connected ? gfx_mix(GREEN, t->view_bg, 38) : t->view_bg);
    gfx_fill_circle(&canvas, MARGIN + 44, y + CARD_H / 2, 14, d->connected ? GREEN : t->fg_dim);
    int tx = MARGIN + 84, room = w - 84 - 24;
    text_draw_fit(&canvas, tx, y + 20, d->name, room, TEXT_HEADING, t->fg);
    text_draw_fit(&canvas, tx, y + 72, second, room, TEXT_BODY, t->fg);
}

static void line(int y, const char *text, enum text_style style, uint32_t colour)
{
    text_draw_fit(&canvas, MARGIN, y, text, canvas.w - 2 * MARGIN, style, colour);
}

static void size_words(char *s, int max, uint32_t bytes)
{
    s[0] = '\0';
    if (bytes < 1024) {
        append_number(s, (int)bytes, max);
        append(s, bytes == 1 ? " byte" : " bytes", max);
    } else if (bytes < 1024 * 1024) {
        append_number(s, (int)((bytes + 512) / 1024), max);
        append(s, " KB", max);
    } else {
        append_number(s, (int)((bytes + 512 * 1024) / (1024 * 1024)), max);
        append(s, " MB", max);
    }
}

static void file_line(char *s, int max)
{
    int moving = now.file_state == K86_CONNEKT_FILE_SENDING || now.file_state == K86_CONNEKT_FILE_RECEIVING;
    s[0] = '\0';
    if (now.file_state == K86_CONNEKT_FILE_DONE || now.file_state == K86_CONNEKT_FILE_FAILED) {
        append(s, now.file_name, max);
        append(s, ": ", max);
        append(s, now.file_message, max);
        return;
    }
    append(s, now.file_state == K86_CONNEKT_FILE_WAITING ? "Waiting for " : now.file_incoming ? "Receiving " : "Sending ",
           max);
    if (now.file_state == K86_CONNEKT_FILE_WAITING) {
        append(s, now.file_device, max);
        append(s, " to take ", max);
    }
    append(s, now.file_name, max);
    if (moving && now.file_size) {
        append(s, ": ", max);
        append_number(s, (int)((uint64_t)now.file_moved * 100 / now.file_size), max);
        append(s, "%", max);
    }
}

/* The list of cards: the paired devices, or those found while pairing. */
static void draw_cards(void)
{
    const struct theme *t = theme_get();
    int top = list_top(), bottom = list_bottom();
    for (int i = 0; i < rows(); i++) {
        int y = top + i * (CARD_H + CARD_GAP) - scroll_y;
        if (y < top - CARD_H || y > bottom)
            continue;
        if (screen == S_PAIR) {
            copy(details[i], now.found[i].phone ? "Phone, " : "Computer, ", sizeof(details[i]));
            append(details[i], now.found[i].address, sizeof(details[i]));
            draw_card_at(y, &now.found[i], held == 100 + i, details[i]);
        } else {
            const struct k86_connekt_device *d = &now.devices[order[i]];
            about(details[i], sizeof(details[i]), d);
            if (!d->connected && !d->mine)
                copy(details[i], "Not connected", sizeof(details[i]));
            draw_card_at(y, d, chosen_place() == i, d->connected ? details[i] : "Not connected");
        }
    }
    if (screen == S_PAIR && !now.nfound)
        text_draw(&canvas, MARGIN, top + 12, "Looking for devices...", TEXT_BODY, t->fg_dim);
    if (screen == S_HOME && !now.ndevices) {
        card_frame(MARGIN, top, canvas.w - 2 * MARGIN, CARD_H, t->border, 3, t->window_bg);
        text_draw_fit(&canvas, MARGIN + 28, top + 20, "Nothing paired", canvas.w - 2 * MARGIN - 56, TEXT_HEADING, t->fg_dim);
        text_draw_fit(&canvas, MARGIN + 28, top + 72, "Pair a device to get started.", canvas.w - 2 * MARGIN - 56,
                      TEXT_BODY, t->fg_dim);
    }
}

static void draw(void)
{
    const struct theme *t = theme_get();
    char text[160];
    gfx_fill_rect(&canvas, 0, 0, canvas.w, canvas.h, t->window_bg);
    int y = BAR_H + 16;
    switch (screen) {
    case S_UNAVAILABLE:
        draw_bar("LiteConnekt");
        line(y, "LiteConnekt isn't running on this phone.", TEXT_BODY, t->fg);
        break;
    case S_OFF:
        draw_bar("LiteConnekt");
        line(y, "Link this phone with a computer on your Wi-Fi.", TEXT_BODY, t->fg);
        line(y + 40, "It's off: nothing can reach this phone.", TEXT_BODY, t->fg_dim);
        break;
    case S_HOME:
        draw_bar("LiteConnekt");
        if (now.ndevices)
            sort_devices();
        draw_cards();
        gfx_fill_rect(&canvas, 0, 0, canvas.w, BAR_H, t->window_bg);    /* cards scrolled under the bar */
        draw_bar("LiteConnekt");
        if (file_shown) {
            file_line(text, sizeof(text));
            line(list_bottom() + 16, text, TEXT_BODY, now.file_state == K86_CONNEKT_FILE_FAILED ? t->destructive : t->fg);
        } else if (!now.listening) {
            line(list_bottom() + 16, "Others can't reach this phone: is another program using its port?", TEXT_SMALL,
                 t->destructive);
        } else {
            copy(text, "This phone: ", sizeof(text));
            append(text, now.name, sizeof(text));
            if (now.own_address[0]) {
                append(text, ", ", sizeof(text));
                append(text, now.own_address, sizeof(text));
            }
            line(list_bottom() + 16, text, TEXT_SMALL, t->fg_dim);
        }
        break;
    case S_OFFER:
        draw_bar("A File for You");
        copy(text, now.file_device, sizeof(text));
        append(text, " wants to send you a file:", sizeof(text));
        line(y, text, TEXT_BODY, t->fg);
        line(y + 56, now.file_name, TEXT_HEADING, t->fg);
        size_words(text, sizeof(text), now.file_size);
        line(y + 112, text, TEXT_BODY, t->fg_dim);
        line(y + 168, "If you save it, it goes in Documents/Received.", TEXT_BODY, t->fg_dim);
        break;
    case S_FORGET: {
        const struct k86_connekt_device *d = chosen_device();
        draw_bar("Forget This Device");
        copy(text, "Forget ", sizeof(text));
        append(text, d ? d->name : "it", sizeof(text));
        append(text, "?", sizeof(text));
        line(y, text, TEXT_HEADING, t->fg);
        line(y + 56, "To link it again you'll compare a new code.", TEXT_BODY, t->fg_dim);
        break;
    }
    case S_PAIR:
        draw_bar("Pair a Device");
        line(y, "Open Pair a Device on the other one too.", TEXT_BODY, t->fg);
        if (now.pair_state == K86_CONNEKT_PAIR_CONNECTING)
            line(y + 40, "Connecting...", TEXT_BODY, t->fg_dim);
        else if (note[0])
            line(y + 40, note, TEXT_BODY, t->destructive);
        draw_cards();
        gfx_fill_rect(&canvas, 0, 0, canvas.w, list_top() - 8, t->window_bg);
        draw_bar("Pair a Device");
        line(y, "Open Pair a Device on the other one too.", TEXT_BODY, t->fg);
        if (now.pair_state == K86_CONNEKT_PAIR_CONNECTING)
            line(y + 40, "Connecting...", TEXT_BODY, t->fg_dim);
        else if (note[0])
            line(y + 40, note, TEXT_BODY, t->destructive);
        break;
    case S_CODE:
    case S_WAIT: {
        draw_bar("Compare the Codes");
        copy(text, screen == S_CODE ? "Does " : "Waiting for ", sizeof(text));
        append(text, now.pair_name, sizeof(text));
        append(text, screen == S_CODE ? " show this same code?" : " to confirm the code.", sizeof(text));
        line(y, text, TEXT_BODY, t->fg);
        char code[8] = { now.code[0], now.code[1], now.code[2], ' ', now.code[3], now.code[4], now.code[5], 0 };
        text_draw(&canvas, (canvas.w - text_width(code, TEXT_LARGE)) / 2, y + 120, code, TEXT_LARGE, t->fg);
        if (screen == S_CODE)
            line(y + 300, "If they differ, say they don't match.", TEXT_SMALL, t->fg_dim);
        break;
    }
    case S_RESULT:
        draw_bar("LiteConnekt");
        if (now.pair_state == K86_CONNEKT_PAIR_DONE) {
            copy(text, "Paired with ", sizeof(text));
            append(text, now.pair_name, sizeof(text));
            append(text, ".", sizeof(text));
            line(y, text, TEXT_BODY, t->fg);
        } else {
            line(y, "Not paired.", TEXT_BODY, t->fg);
            line(y + 40, now.pair_message, TEXT_BODY, t->destructive);
        }
        break;
    }
    if (!now.may_change && !file_shown && (screen == S_OFF || screen == S_HOME))
        line(buttons[0].r.y - 40, "Only an admin can change this.", TEXT_SMALL, t->fg_dim);
    for (int i = 0; i < nbuttons; i++)
        draw_button(i);
    k86_present(0, 0, canvas.w, canvas.h);
}

/* --- asking the shell -------------------------------------------------------------------------- */

static int call(int op, const struct k86_connekt *with)
{
    static struct k86_connekt c;
    memset(&c, 0, sizeof(c));
    c.op = op;
    if (with) {
        memcpy(c.id, with->id, sizeof(c.id));
        memcpy(c.code, with->code, sizeof(c.code));
        memcpy(c.address, with->address, sizeof(c.address));
        c.serial = with->serial;
    }
    int err = k86_connekt(&c);
    if (err != -ENOSYS)
        now = c;
    return err;
}

static void refresh(int always)
{
    static struct k86_connekt before;
    before = now;
    call(pairing ? K86_CONNEKT_PAIR : K86_CONNEKT_STATUS, 0);
    before.op = now.op;
    if (always || memcmp(&before, &now, sizeof(now))) {
        arrange();
        draw();
    }
}

static void open_pairing(void)
{
    pairing = 1;
    note[0] = '\0';
    refresh(1);
}

static void close_pairing(void)
{
    pairing = 0;
    call(K86_CONNEKT_PAIR_CLOSE, 0);
    refresh(1);
}

static void connect_to(int i)
{
    static struct k86_connekt with;
    memset(&with, 0, sizeof(with));
    if (i < 0 || i >= now.nfound)
        return;
    copy(with.address, now.found[i].address, sizeof(with.address));
    int err = call(K86_CONNEKT_DIAL, &with);
    copy(note, err == -EINVAL ? "That address doesn't look right." : err ? "That didn't work." : "", sizeof(note));
    refresh(1);
}

static void answer(int yes)
{
    static struct k86_connekt with;
    memset(&with, 0, sizeof(with));
    memcpy(with.id, now.pair_id, sizeof(with.id));
    memcpy(with.code, now.code, sizeof(with.code));
    call(yes ? K86_CONNEKT_ACCEPT : K86_CONNEKT_REJECT, &with);
    refresh(1);
}

static void press(int i)
{
    if (i < 0 || i >= nbuttons || buttons[i].disabled)
        return;
    static struct k86_connekt with;
    memset(&with, 0, sizeof(with));
    const struct k86_connekt_device *d = chosen_device();
    switch (screen) {
    case S_OFF:
        call(K86_CONNEKT_ON, 0);
        refresh(1);
        break;
    case S_HOME:
        if (d && i == 0) {                      /* Files on or off for it */
            memcpy(with.id, d->id, sizeof(with.id));
            with.serial = !d->shared;
            call(K86_CONNEKT_SHARE, &with);
            k86_logf("connekt: files %s for %s", with.serial ? "on" : "off", d->name);
        } else if (d && i == 1) {
            forgetting = 1;
            k86_logf("connekt: forget %s?", d->name);
        } else if (!strcmp(buttons[i].label, "Pair a Device")) {
            open_pairing();
            return;
        } else {
            with.serial = now.file_serial;
            call(K86_CONNEKT_CANCEL, &with);
        }
        refresh(1);
        break;
    case S_FORGET:
        forgetting = 0;
        if (i == 0 && d) {
            memcpy(with.id, d->id, sizeof(with.id));
            call(K86_CONNEKT_FORGET, &with);
            has_chosen = 0;
        }
        refresh(1);
        break;
    case S_CODE:
        answer(i == 0);
        break;
    case S_OFFER:
        if (i == 0 && k86_uptime_ms() - offer_since < GUARD_MS)
            break;
        with.serial = offer_serial;
        call(i == 0 ? K86_CONNEKT_TAKE : K86_CONNEKT_DECLINE, &with);
        refresh(1);
        break;
    case S_WAIT:
        close_pairing();
        break;
    case S_RESULT:
        close_pairing();
        if (i == 1)
            open_pairing();
        break;
    default:
        break;
    }
}

/* Back: one screen back. */
static void go_back(void)
{
    switch (screen) {
    case S_PAIR: case S_WAIT: case S_RESULT:
        close_pairing();
        break;
    case S_CODE:
        answer(0);
        break;
    case S_FORGET:
        forgetting = 0;
        refresh(1);
        break;
    case S_HOME:
        has_chosen = 0;
        refresh(1);
        break;
    default:
        break;
    }
}

/* --- events ------------------------------------------------------------------------------------ */

static int inside(struct gfx_rect r, int x, int y, int slop)
{
    return x >= r.x - slop && x < r.x + r.w + slop && y >= r.y - slop && y < r.y + r.h + slop;
}

/* A finger: a card or button goes down and must come up on the same one. A drag
 * on the list scrolls it instead. */
static int press_x, press_y, press_scroll, press_card = -1, dragging;

static int card_at(int x, int y)
{
    if ((screen != S_HOME && screen != S_PAIR) || y < list_top() || y >= list_bottom())
        return -1;
    int i = (y - list_top() + scroll_y) / (CARD_H + CARD_GAP);
    int in = (y - list_top() + scroll_y) % (CARD_H + CARD_GAP) < CARD_H;
    return in && i >= 0 && i < rows() && x >= MARGIN && x < canvas.w - MARGIN ? i : -1;
}

static void pointer(const struct k86_event *ev)
{
    struct wg_pointer p = wg_pointer_make(ev->x, ev->y, ev->buttons, ev->changed, ev->time_ms);
    struct gfx_rect b = back_rect();
    if (p.down) {
        press_x = p.x;
        press_y = p.y;
        press_scroll = scroll_y;
        dragging = 0;
        held = B_NONE;
        press_card = -1;
        back_held = can_go_back() && inside(b, p.x, p.y, 12) && p.y < BAR_H;
        for (int i = 0; i < nbuttons; i++)
            if (inside(buttons[i].r, p.x, p.y, 0) && !buttons[i].disabled)
                held = i;
        press_card = held == B_NONE ? card_at(p.x, p.y) : -1;
        if (screen == S_PAIR && press_card >= 0)
            held = 100 + press_card;
        draw();
        return;
    }
    if (ev->buttons && !p.up) {                 /* moving with the finger down */
        int dy = p.y - press_y;
        if (!dragging && (dy > 24 || dy < -24) && press_card >= 0)
            dragging = 1;
        if (dragging) {
            scroll_y = press_scroll - dy;
            clamp_scroll();
            held = B_NONE;
            draw();
        }
        return;
    }
    if (!p.up)
        return;
    int was = held, was_back = back_held, card = press_card;
    held = B_NONE;
    back_held = 0;
    press_card = -1;
    if (dragging) {
        dragging = 0;
        draw();
        return;
    }
    if (was_back && inside(b, p.x, p.y, 12)) {
        go_back();
        return;
    }
    if (was >= 0 && was < nbuttons && inside(buttons[was].r, p.x, p.y, 0)) {
        press(was);
        return;
    }
    if (card >= 0 && card_at(p.x, p.y) == card) {
        if (screen == S_PAIR) {
            connect_to(card);
        } else {
            has_chosen = 1;
            memcpy(chosen_id, now.devices[order[card]].id, sizeof(chosen_id));
            arrange();
            draw();
        }
        return;
    }
    draw();
}

static void key(const struct key_event *k)
{
    if (!k->pressed)
        return;
    if (k->key == KEY_ESC)                      /* the phone's Back, when asked for */
        go_back();
}

int main(void)
{
    if (k86_window_open(&win))
        return 1;
    canvas = (struct gfx_surface){ win.canvas, win.w, win.h, win.stride };
    k86_window_bare(1);
    refresh(1);
    k86_call(SYS_TIMER_SET, REFRESH_MS, 0, 0, 0);
    for (;;) {
        struct k86_event ev;
        k86_back_wanted(can_go_back());
        if (k86_wait_event(&ev))
            return 1;
        switch (ev.type) {
        case K86_EVENT_KEY:     key(&ev.key); break;
        case K86_EVENT_POINTER: pointer(&ev); break;
        case K86_EVENT_SCROLL:
            scroll_y += ev.id * 40;
            clamp_scroll();
            draw();
            break;
        case K86_EVENT_TIMER:   refresh(0); break;
        case K86_EVENT_THEME:   draw(); break;
        case K86_EVENT_RESIZE:  canvas.w = ev.x; canvas.h = ev.y; arrange(); draw(); break;
        case K86_EVENT_CLOSE:   return 0;
        default:                break;
        }
    }
}

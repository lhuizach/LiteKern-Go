/* LiteKern X — Settings: the Network page (kernel/net.h, the Linux port's
 * phase L5). LiteKern Go: the Wi-Fi page, in the kit's cards and rows (ui.h).
 *
 * A switch for Wi-Fi, the network joined, then the others in range, strongest
 * first, and "Look for networks again". A tap joins an open network, asks for
 * the password of a secured one it doesn't know (or whose password was
 * refused), and opens a panel for one that's saved or joined: Connect, its IP
 * address, Forget. The panel slides up over the dimmed page. While a network is
 * being joined, the loading ring turns on its row, until it's connected, the
 * password is refused, or JOIN_MS has gone by. A wired port,
 * where there is one, has a row too. The state and the list refresh every 2 s
 * while the page shows, but not under a finger, a panel or the password box.
 * Actions are logged ("user: settings: network ...") for the tests. */
#include "apps/settings/network.h"
#include "kernel/errno.h"
#include "kernel/string.h"
#include "kernel/text.h"
#include "kernel/theme.h"

#define ID_SWITCH 1
#define ID_RESCAN 2
#define ID_NET    100                   /* + the network's index */
#define DIM 130                         /* how much darker the page is behind the panel */
#define PANEL_R 40
#define PANEL_HEAD 164                  /* the handle, the name and the line under it */
#define SLIDE_MS 180
#define JOIN_MS 30000                   /* longer than this: it didn't connect */
#define LOOK_MS 500                     /* while joining, how often the state is read */

static struct gfx_surface *c;
static struct k86_net net;
static struct k86_wifi wifi[K86_WIFI_MAX];
static int nwifi;
static struct ui_list list;
static char status[96];
static int status_bad, touching;
static char joining[K86_SSID_MAX];      /* asked to join, no answer yet ("": none) */
static uint32_t joining_since, looked_at;
static struct wg_dialog dialog;
static int asking;                      /* the password dialog shows */
static char asking_for[K86_SSID_MAX];
static char body[160];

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

int network_page_available(void)
{
    struct k86_net n;
    memset(&n, 0, sizeof(n));
    int err = k86_net_status(&n);
    int yes = !err && (n.wired != K86_NET_NONE || n.wifi != K86_NET_NONE);
    k86_logf("settings: network %s (wired %d, Wi-Fi %d, %d)", yes ? "page" : "none", n.wired, n.wifi, err);
    return yes;
}

/* --- what there is -------------------------------------------------------------------------- */

static int wifi_is_on(void)
{
    return net.wifi != K86_NET_NONE && net.wifi != K86_NET_OFF;
}

static const char *strength(int pct)
{
    return pct >= 75 ? "excellent" : pct >= 50 ? "good" : pct >= 25 ? "fair" : "weak";
}

static int bars(int pct)
{
    return pct >= 75 ? 4 : pct >= 50 ? 3 : pct >= 25 ? 2 : 1;
}

/* The loading ring is on it. */
static int is_busy(const struct k86_wifi *w)
{
    return !strcmp(joining, w->ssid) || (!joining[0] && net.wifi == K86_NET_CONNECTING && !strcmp(net.ssid, w->ssid));
}

/* The one joined, or being joined. */
static int is_current(const struct k86_wifi *w)
{
    if (joining[0])                     /* the old one may still say it's joined, for a moment */
        return !strcmp(joining, w->ssid);
    return w->connected || ((net.wifi == K86_NET_UP || net.wifi == K86_NET_CONNECTING) && !strcmp(net.ssid, w->ssid));
}

static int is_refused(const struct k86_wifi *w)
{
    return strcmp(joining, w->ssid) && net.wifi == K86_NET_WRONG_KEY && !strcmp(net.ssid, w->ssid);
}

/* Read the state and the networks; 1 if anything changed. */
static int reload(void)
{
    struct k86_net before = net;
    static struct k86_wifi old[K86_WIFI_MAX];
    int nold = nwifi;
    memcpy(old, wifi, sizeof(old));
    memset(&net, 0, sizeof(net));
    k86_net_status(&net);
    memset(wifi, 0, sizeof(wifi));
    int n = wifi_is_on() ? k86_net_scan(wifi, K86_WIFI_MAX) : 0;
    nwifi = n < 0 ? 0 : n > K86_WIFI_MAX ? K86_WIFI_MAX : n;
    return memcmp(&before, &net, sizeof(net)) || nold != nwifi || memcmp(old, wifi, sizeof(old));
}

/* --- the page -------------------------------------------------------------------------------- */

static char subs[K86_WIFI_MAX][64];

static void network_row(int i)
{
    const struct k86_wifi *w = &wifi[i];
    char *d = subs[i];
    int current = is_current(w), refused = is_refused(w), busy = is_busy(w);
    if (current && !busy && net.wifi == K86_NET_UP && net.address[0]) {
        copy(d, net.address, 64);
        append(d, ", signal ", 64);
        append(d, strength(w->signal), 64);
    } else {
        copy(d, current || busy ? "Connecting..." : refused ? "Wrong password" : w->known ? "Saved"
                        : w->secure ? "Secured" : "Open", 64);
    }
    ui_add(&list, (struct ui_row){ .kind = UI_NETWORK, .id = ID_NET + i, .label = w->ssid, .sub = d,
                                   .bars = bars(w->signal), .locked = w->secure, .bad = refused, .busy = busy });
}

static const char *wired_words(void)
{
    return net.wired == K86_NET_OFF ? "No cable" : net.wired == K86_NET_UP ? net.address
           : net.wired == K86_NET_CONNECTING ? "Connecting..." : "Not connected";
}

static void build(void)
{
    ui_clear(&list, c->w);
    if (net.wifi != K86_NET_NONE) {
        ui_add(&list, (struct ui_row){ .kind = UI_SWITCH, .id = ID_SWITCH, .label = "Wi-Fi", .on = wifi_is_on() });
    }
    if (net.wired != K86_NET_NONE) {    /* a wired port: none on the phone */
        ui_gap(&list);
        ui_add(&list, (struct ui_row){ .kind = UI_VALUE, .id = UI_NONE, .label = "Ethernet", .value = wired_words() });
    }
    if (!wifi_is_on()) {
        ui_note(&list, net.wifi == K86_NET_NONE ? "No Wi-Fi on this phone." : "Wi-Fi is switched off.", 0);
        return;
    }
    for (int i = 0; i < nwifi; i++)
        if (is_current(&wifi[i])) {
            ui_caption(&list, net.wifi == K86_NET_UP && !joining[0] ? "Connected" : "Joining");
            network_row(i);
        }
    int others = 0;
    for (int i = 0; i < nwifi; i++)
        if (!is_current(&wifi[i])) {
            if (!others++)
                ui_caption(&list, "Other networks");
            network_row(i);
        }
    ui_gap(&list);
    ui_add(&list, (struct ui_row){ .kind = UI_ACTION, .id = ID_RESCAN, .label = "Look for networks again" });
    ui_note(&list, status[0] ? status : !nwifi ? "Looking for networks..."
                                      : "Tap a saved network to connect or forget it.", status[0] && status_bad);
}

static void paint(void)                 /* the page, not yet shown */
{
    build();
    ui_draw(&list, c);
}

/* --- the panel for a saved or joined network ------------------------------------------------- */

enum act { A_NONE = -1, A_CONNECT, A_FORGET, A_CLOSE, A_OUTSIDE };

static int panel;                       /* it shows */
static int slide;                       /* 0..256: how far up it is */
static struct k86_wifi chosen;
static int chosen_current;
static int panel_pressed = A_NONE;
static uint32_t under[720 * 1280];      /* the dimmed page behind it */

struct panel_row {
    enum act act;                       /* A_NONE: only tells */
    struct ui_row row;
    struct gfx_rect r;                  /* in the body, with the panel all the way up */
};
static struct panel_row prow[4];
static int nprow, panel_h;

static void panel_layout(void)
{
    static char address[24];
    int y = PANEL_HEAD, w = c->w - 2 * UI_SIDE;
    nprow = 0;
#define ROW(a, ...) (prow[nprow++] = (struct panel_row){ a, { __VA_ARGS__ }, { UI_SIDE, y, w, UI_ROW_H } }, y += UI_ROW_H)
    if (chosen_current && net.address[0]) {
        copy(address, net.address, sizeof(address));
        ROW(A_NONE, .kind = UI_VALUE, .label = "IP address", .value = address);
    }
    if (!chosen_current)
        ROW(A_CONNECT, .kind = UI_ACTION, .label = "Connect");
    if (chosen.known)
        ROW(A_FORGET, .kind = UI_DANGER, .label = "Forget This Network");
    if (nprow)
        y += 28;
    ROW(A_CLOSE, .kind = UI_ACTION, .label = "Close");
#undef ROW
    panel_h = y + 28;
    for (int i = 0; i < nprow; i++)
        prow[i].r.y += c->h - panel_h;
}

static void panel_draw(void)
{
    const struct theme *t = theme_get();
    int dy = (256 - slide) * panel_h / 256, top = c->h - panel_h + dy;
    for (int y = 0; y < c->h; y++)
        memcpy(c->px + y * c->stride, under + y * c->w, (size_t)c->w * 4);
    uint32_t bg = t->light ? ui_bg() : 0x2a2a2f, card = ui_card_colour();
    gfx_fill_round_rect(c, 0, top, c->w, panel_h + PANEL_R, PANEL_R, bg);
    gfx_fill_round_rect(c, c->w / 2 - 40, top + 16, 80, 8, 4, t->fg_dim);
    int tw = text_width(chosen.ssid, TEXT_HEADING), room = c->w - 2 * UI_SIDE;
    text_draw_fit(c, tw < room ? (c->w - tw) / 2 : UI_SIDE, top + 48, chosen.ssid, room, TEXT_HEADING, t->fg);
    char line[64];
    copy(line, !chosen_current ? "Saved" : is_busy(&chosen) ? "Connecting" : "Connected", sizeof(line));
    append(line, ", signal ", sizeof(line));
    append(line, strength(chosen.signal), sizeof(line));
    text_draw(c, (c->w - text_width(line, TEXT_SMALL)) / 2, top + 108, line, TEXT_SMALL, t->fg_dim);
    for (int i = 0; i < nprow; i++) {   /* rows that follow on share a card */
        int end = i;
        while (end + 1 < nprow && prow[end + 1].r.y == prow[end].r.y + UI_ROW_H)
            end++;
        struct gfx_rect box = prow[i].r;
        box.y += dy;
        box.h = prow[end].r.y + UI_ROW_H - prow[i].r.y;
        gfx_fill_rect(c, box.x, box.y, box.w, box.h, card);
        for (int k = i; k <= end; k++) {
            struct gfx_rect r = prow[k].r;
            r.y += dy;
            if (prow[k].act != A_NONE && panel_pressed == (int)prow[k].act)
                gfx_fill_rect(c, r.x, r.y, r.w, r.h, ui_lit_colour());
            if (k > i)
                gfx_fill_rect(c, r.x + UI_PAD, r.y, r.w - UI_PAD, 1, ui_divider_colour());
            ui_row_draw(c, r, &prow[k].row);
        }
        gfx_round_corners(c, box.x, box.y, box.w, box.h, UI_RADIUS, bg);
        i = end;
    }
    ui_present_page(DIM);
}

static void panel_open(int i)
{
    chosen = wifi[i];
    chosen_current = is_current(&wifi[i]);
    panel = 1;
    panel_pressed = A_NONE;
    paint();                            /* the page as it is, dimmed once */
    gfx_darken(c, 0, 0, c->w, c->h, DIM);
    for (int y = 0; y < c->h && (y + 1) * c->w <= (int)(sizeof(under) / 4); y++)
        memcpy(under + y * c->w, c->px + y * c->stride, (size_t)c->w * 4);
    panel_layout();
    k86_logf("settings: network panel %s", chosen.ssid);
    slide = 0;
    wg_animate(&slide, 0, 256, SLIDE_MS, panel_draw, k86_uptime_ms);
}

static void panel_close(void)
{
    wg_animate(&slide, 256, 0, SLIDE_MS * 2 / 3, panel_draw, k86_uptime_ms);
    panel = 0;
}

/* --- drawing --------------------------------------------------------------------------------- */

void network_page_draw(void)
{
    if (panel) {
        panel_draw();
        return;
    }
    paint();
    if (asking)
        wg_dialog_show(c, &dialog);
    ui_present_page(asking ? WG_DIALOG_DIM(dialog.appear) : 0);
}

void network_page_layout(void)
{
    if (asking)
        wg_dialog_layout(&dialog, c->w, c->h);
}

void network_page_open(struct gfx_surface *canvas)
{
    c = canvas;
    ui_reset(&list);
    asking = panel = touching = 0;
    status[0] = '\0';
    joining[0] = '\0';
    memset(&net, 0, sizeof(net));
    nwifi = 0;
    reload();
    network_page_draw();
}

static void say(const char *what, int bad);

/* Has the join asked for been answered? 1 if so: the ring stops. */
static int settle(void)
{
    if (!joining[0])
        return 0;
    if (net.wifi == K86_NET_UP && !strcmp(net.ssid, joining)) {
        k86_logf("settings: network %s: connected", joining);
        say("Connected.", 0);
    } else if ((net.wifi == K86_NET_WRONG_KEY && !strcmp(net.ssid, joining)) || !wifi_is_on()) {
        status[0] = '\0';                   /* the row says why, or Wi-Fi is off */
    } else if (k86_uptime_ms() - joining_since >= JOIN_MS) {
        k86_logf("settings: network %s: no answer", joining);
        say("Couldn't connect.", 1);
    } else {
        return 0;
    }
    joining[0] = '\0';
    return 1;
}

void network_page_tick(void)
{
    if (asking || panel || touching)
        return;
    int changed = reload();
    if (settle() || changed)
        network_page_draw();
}

int network_page_spinning(void)
{
    return !asking && !panel && (joining[0] || (wifi_is_on() && net.wifi == K86_NET_CONNECTING));
}

/* A frame of the ring: only its square is drawn again. Every LOOK_MS the state is
 * read too. */
void network_page_frame(uint32_t now_ms)
{
    if (!network_page_spinning())
        return;
    if (now_ms - looked_at >= LOOK_MS) {
        looked_at = now_ms;
        network_page_tick();
        if (!network_page_spinning())
            return;
    }
    for (int i = 0; i < list.n; i++) {
        if (list.item[i].type != UI_ITEM_ROW || !list.item[i].row.busy)
            continue;
        struct gfx_rect r = list.item[i].r;
        r.y -= list.scroll;
        if (r.y < 0 || r.y + r.h > c->h)
            continue;                   /* scrolled out of sight (or half: left still) */
        struct gfx_rect drawn = ui_busy_ring(c, r, i == list.pressed || i == list.focus ? ui_lit_colour()
                                                                                        : ui_card_colour());
        ui_present(drawn.x, drawn.y, drawn.w, drawn.h);
    }
}

/* --- joining --------------------------------------------------------------------------------- */

static void say(const char *what, int bad)      /* the line under the list */
{
    copy(status, what, sizeof(status));
    status_bad = bad;
}

static void join(const char *ssid, const char *password)
{
    int err = k86_net_join(ssid, password);
    k86_logf("settings: network join %s: %s", ssid, err ? "refused" : "asked");
    say(err == -EINVAL ? "A Wi-Fi password is 8 to 63 characters." : err ? "That didn't work." : "", err != 0);
    if (!err) {                             /* the ring turns until there's an answer */
        copy(joining, ssid, sizeof(joining));
        joining_since = looked_at = k86_uptime_ms();
    }
    reload();
    settle();
    network_page_draw();
}

static void ask_password(const char *ssid, const char *error)
{
    copy(asking_for, ssid, sizeof(asking_for));
    copy(body, "The password for ", sizeof(body));
    append(body, asking_for, sizeof(body));
    append(body, ".", sizeof(body));
    wg_dialog_init(&dialog, "Wi-Fi Password", body, "Connect", WG_BUTTON_SUGGESTED, 1);
    dialog.entry.secret = 1;
    if (error)
        wg_dialog_set_body(&dialog, error, 1);
    asking = 1;
    wg_dialog_layout(&dialog, c->w, c->h);
    dialog.appear = 0;                      /* it fades in, the card rising */
    wg_animate(&dialog.appear, 0, 256, 180, network_page_draw, k86_uptime_ms);
}

static void password_done(void)
{
    const char *p = dialog.entry.text;
    int n = (int)strlen(p);
    if (n < 8 || n > 63) {
        wg_dialog_set_body(&dialog, "A Wi-Fi password is 8 to 63 characters.", 1);
        wg_dialog_draw(c, &dialog);
        ui_present(dialog.r.x, dialog.r.y, dialog.r.w, dialog.r.h);
        return;
    }
    asking = 0;
    join(asking_for, p);
}

static void forget(const char *ssid)
{
    int err = k86_net_forget(ssid);
    if (!strcmp(joining, ssid))
        joining[0] = '\0';
    k86_logf("settings: network forget %s: %s", ssid, err ? "refused" : "done");
    say(err ? "That didn't work." : "Forgotten.", err != 0);
    reload();
    network_page_draw();
}

static void set_wifi(int on)
{
    int err = k86_net_wifi(on);
    joining[0] = '\0';
    k86_logf("settings: network Wi-Fi %s: %s", on ? "on" : "off", err ? "refused" : "done");
    say(err ? "That didn't work." : "", err != 0);
    reload();
    network_page_draw();
}

/* A row of the page was tapped. */
static void tapped(int id)
{
    if (id == ID_SWITCH) {
        set_wifi(!wifi_is_on());
    } else if (id == ID_RESCAN) {
        say("Looking for networks...", 0);
        reload();
        network_page_draw();
        status[0] = '\0';                   /* the next redraw has the usual line */
    } else if (id >= ID_NET && id - ID_NET < nwifi) {
        const struct k86_wifi *w = &wifi[id - ID_NET];
        status[0] = '\0';
        if (is_refused(w))
            ask_password(w->ssid, "That password was refused. Type it again.");
        else if (is_current(w) || w->known)
            panel_open(id - ID_NET);
        else if (w->secure)
            ask_password(w->ssid, 0);
        else
            join(w->ssid, "");
    }
}

/* --- input ------------------------------------------------------------------------------------ */

static void dialog_result(int ch)
{
    if (ch == 0) {
        asking = 0;
        network_page_draw();
    } else if (ch > 0) {
        password_done();
    } else if (dialog.dirty) {
        wg_dialog_draw(c, &dialog);
        ui_present(dialog.r.x, dialog.r.y, dialog.r.w, dialog.r.h);
    }
}

static enum act panel_at(int x, int y)
{
    if (y < c->h - panel_h)
        return A_OUTSIDE;
    for (int i = 0; i < nprow; i++) {
        struct gfx_rect r = prow[i].r;
        if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h)
            return prow[i].act;
    }
    return A_NONE;
}

static void panel_chose(enum act a)
{
    if (a == A_NONE)
        return;
    panel_close();
    if (a == A_CONNECT)
        join(chosen.ssid, "");              /* it's saved: the password it has */
    else if (a == A_FORGET)
        forget(chosen.ssid);
    else
        network_page_draw();
}

static void panel_pointer(const struct wg_pointer *p)
{
    int at = (int)panel_at(p->x, p->y);
    if (p->down) {
        panel_pressed = at;
        panel_draw();
    } else if (p->up) {
        int was = panel_pressed;
        panel_pressed = A_NONE;
        if (was == at && at != A_NONE)
            panel_chose((enum act)at);
        else
            panel_draw();
    }
}

void network_page_pointer(const struct k86_event *ev)
{
    struct wg_pointer p = wg_pointer_make(ev->x, ev->y, ev->buttons, ev->changed, ev->time_ms);
    if (asking) {
        dialog_result(wg_dialog_pointer(&dialog, &p));
        return;
    }
    if (panel) {
        panel_pointer(&p);
        return;
    }
    touching = p.held;                      /* no refresh while a finger is on a row */
    int id = ui_pointer(&list, ev);
    if (id != UI_NONE) {
        tapped(id);
        if (!asking && !panel)
            network_page_draw();
        return;
    }
    if (list.dirty)
        network_page_draw();
}

void network_page_scroll(const struct k86_event *ev)
{
    if (asking || panel)
        return;
    ui_wheel(&list, ev->id);
    if (list.dirty)
        network_page_draw();
}

void network_page_key(const struct key_event *k)
{
    if (asking) {
        dialog_result(wg_dialog_key(&dialog, k));
        return;
    }
    if (panel) {
        if (k->pressed && k->key == KEY_ESC)
            panel_chose(A_CLOSE);
        return;
    }
    int id = ui_key(&list, k);
    if (id != UI_NONE)
        tapped(id);
    else if (list.dirty)
        network_page_draw();
}

struct ui_list *network_page_ui(void)
{
    return &list;
}

int network_page_busy(void)
{
    return asking || panel;
}

int network_page_typing(void)
{
    return asking;
}

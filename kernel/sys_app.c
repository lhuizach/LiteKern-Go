#include "kernel/sys_app.h"
#include "kernel/setup.h"
#include "kernel/errno.h"
#include "kernel/desktop.h"
#include "kernel/iconpack.h"
#include "kernel/driver.h"
#include "kernel/ec.h"
#include "kernel/fat32.h"
#include "kernel/hwprobe.h"
#include "kernel/font.h"
#include "kernel/lkx.h"
#include "kernel/lockscreen.h"
#include "kernel/machine.h"
#include "kernel/net.h"
#include "kernel/users.h"
#include "kernel/kern86_abi.h"
#include "kernel/printk.h"
#include "kernel/rtc.h"
#include "kernel/autolock.h"
#include "kernel/family.h"
#include "kernel/famrules.h"
#include "kernel/settings.h"
#include "kernel/storage.h"
#include "kernel/string.h"
#include "kernel/theme.h"
#include "kernel/user.h"
#include "kernel/wallpaper.h"
#include "kernel/wm.h"
#ifdef LKX_CONNEKT
#include "platform/connekthost.h"
#endif

/* Copy a NUL-terminated string from the app, checking every byte's page. */
static int user_string(char *dst, uintptr_t src, int max)
{
    for (int i = 0; i < max; i++) {
        if (user_check(src + (uint32_t)i, 1, 0))
            return -EFAULT;
        dst[i] = *(const char *)(src + (uint32_t)i);
        if (!dst[i])
            return 0;
    }
    return -EINVAL;                         /* too long */
}

/* --- window ------------------------------------------------------------------ */

/* The app's window was opened for it when it started: map its pixels in as
 * the canvas. The buffer stays the window's (shared): the app's teardown
 * doesn't free it. */
static int window_open(uintptr_t out)
{
    struct wm_window *w = lkx_window();
    if (!w)
        return -EINVAL;
    if (user_check(out, sizeof(struct k86_window), 1))
        return -EFAULT;
    uint32_t bytes;
    uint32_t *buf = wm_buffer(w, &bytes);
    int err = user_map_shared(K86_CANVAS, (uintptr_t)buf, bytes);
    if (err)
        return err;
    struct gfx_surface *c = wm_content(w);
    *(struct k86_window *)out = (struct k86_window){ c->w, c->h, (uint32_t *)(uintptr_t)K86_CANVAS, c->stride };
    return 0;
}

static int window_present(int x, int y, int w, int h)
{
    struct wm_window *win = lkx_window();
    if (!win || user_check(K86_CANVAS, 4, 1))
        return -EINVAL;                     /* no canvas yet */
    /* The app drew straight into the window's pixels: just show them. */
    wm_damage(win, x, y, w, h);
    wm_present();
    return 0;
}

static int window_header(uintptr_t req)
{
    struct wm_window *w = lkx_window();
    if (!w)
        return -EINVAL;
    if (user_check(req, sizeof(struct k86_header), 0))
        return -EFAULT;
    struct k86_header h = *(const struct k86_header *)req;
    h.title[sizeof(h.title) - 1] = '\0';
    if (h.nbuttons < 0 || h.nbuttons > K86_MAX_BUTTONS)
        return -EINVAL;
    for (int i = 0; i < h.nbuttons; i++)
        if (h.buttons[i].icon < WM_ICON_NONE || h.buttons[i].icon > WM_ICON_HOME)
            return -EINVAL;
    wm_clear_buttons(w);
    for (int i = 0; i < h.nbuttons; i++) {
        h.buttons[i].label[sizeof(h.buttons[i].label) - 1] = '\0';
        wm_add_button(w, h.buttons[i].side == 2 ? WM_FIELD : h.buttons[i].side ? WM_RIGHT : WM_LEFT,
                      (enum wm_icon)h.buttons[i].icon, h.buttons[i].label, h.buttons[i].id);
        wm_select_button(w, i, h.buttons[i].selected);
    }
    wm_set_title(w, h.title);
    wm_present();
    return 0;
}

static int font(uintptr_t out)
{
    if (user_check(out, K86_FONT_BYTES, 1))
        return -EFAULT;
    if (!font_available())
        return -ENODEV;
    memcpy((void *)out, font_glyph(0), K86_FONT_BYTES);
    return 0;
}

/* --- files ---------------------------------------------------------------------- */

static int volumes(uintptr_t out, uintptr_t max)
{
    if (max > STORAGE_MAX || user_check(out, max * sizeof(struct k86_volume), 1))
        return -EFAULT;
    struct k86_volume *v = (struct k86_volume *)out;
    for (int i = 0; i < storage_count() && (uint32_t)i < max; i++) {
        struct storage *s = storage_get(i);
        memset(&v[i], 0, sizeof(v[i]));
        memcpy(v[i].name, s->name, sizeof(v[i].name) - 1);
        v[i].supported = s->supported;
        v[i].read_only = s->supported && s->fat.read_only;
        if (s->why_not)
            for (int k = 0; s->why_not[k] && k < (int)sizeof(v[i].why_not) - 1; k++)
                v[i].why_not[k] = s->why_not[k];
        if (s->supported)
            v[i].free_kib = (uint32_t)(fat_free_bytes(&s->fat) / 1024);
    }
    return storage_count();
}

static char resolved[K86_PATH_MAX];     /* the folder resolve() last found, as the app wrote it */

/* Is `name`, in the folder resolve() just found, one whoever's logged in
 * mustn't see (kernel/settings.h: /LiteKern, someone else's home)? */
static int private_entry(const char *name)
{
    char full[K86_PATH_MAX + K86_NAME_MAX + 2];
    int n = (int)strlen(resolved);
    memcpy(full, resolved, (size_t)n);
    if (!n || full[n - 1] != '/')
        full[n++] = '/';
    memcpy(full + n, name, strlen(name) + 1);
    return settings_private(full);
}

/* The same, for changing it: the LiteKern folder can't be deleted or renamed by an app. */
static int locked_entry(const char *name)
{
    char full[K86_PATH_MAX + K86_NAME_MAX + 2];
    int n = (int)strlen(resolved);
    memcpy(full, resolved, (size_t)n);
    if (!n || full[n - 1] != '/')
        full[n++] = '/';
    memcpy(full + n, name, strlen(name) + 1);
    return settings_locked(full);
}

/* The volume, and the cluster of the folder at `upath` ("/", "/Documents"). */
static int resolve(uintptr_t vol, uintptr_t upath, struct fat_volume **v, uint32_t *dir)
{
    struct storage *s = storage_get((int)vol);
    char path[K86_PATH_MAX];
    if (!s || !s->supported)
        return -ENODEV;
    int err = user_string(path, upath, sizeof(path));
    if (err)
        return err;
    if (path[0] != '/')
        return -EINVAL;
    if (settings_private(path))
        return -EACCES;                     /* someone else's, or the system's (kernel/settings.h) */
    memcpy(resolved, path, sizeof(resolved));
    *v = &s->fat;
    *dir = fat_root(&s->fat);
    for (char *p = path + 1; *p;) {
        char *slash = p;
        while (*slash && *slash != '/')
            slash++;
        char saved = *slash;
        *slash = '\0';
        if (!strcmp(p, ".") || !strcmp(p, ".."))
            return -EINVAL;                 /* plain paths only */
        struct fat_entry e;
        if (*p) {
            if ((err = fat_find(*v, *dir, p, &e)))
                return err;
            if (!e.is_dir)
                return -EINVAL;
            *dir = e.cluster;
        }
        if (!saved)
            break;
        p = slash + 1;
    }
    return 0;
}

struct lister {
    struct k86_dirent *out;
    uint32_t max, n;
};

static int list_fn(void *ctx, const struct fat_entry *e)
{
    struct lister *l = ctx;
    if (private_entry(e->name)) {
        kprintf("fs: %s hidden from %s\n", e->name, users_get(users_current())->name);
        return 0;                           /* not theirs to see: left out */
    }
    if (l->n < l->max) {
        struct k86_dirent *d = &l->out[l->n];
        memset(d, 0, sizeof(*d));
        memcpy(d->name, e->name, sizeof(d->name) - 1);
        d->size = e->size;
        d->is_dir = e->is_dir;
        d->date = e->date;
        d->time = e->time;
    }
    l->n++;
    return 0;
}

static int fs_list(uintptr_t vol, uintptr_t upath, uintptr_t out, uintptr_t max)
{
    struct fat_volume *v;
    uint32_t dir;
    if (max > 4096 || user_check(out, max * sizeof(struct k86_dirent), 1))
        return -EFAULT;
    int err = resolve(vol, upath, &v, &dir);
    if (err)
        return err;
    struct lister l = { (struct k86_dirent *)out, max, 0 };
    err = fat_list(v, dir, list_fn, &l);
    return err < 0 ? err : (int)l.n;
}

static int fs_change(uintptr_t nr, uintptr_t vol, uintptr_t upath, uintptr_t uname, uintptr_t arg)
{
    struct fat_volume *v;
    uint32_t dir;
    char name[K86_NAME_MAX], other[K86_NAME_MAX];
    int err = resolve(vol, upath, &v, &dir);
    if (!err)
        err = user_string(name, uname, sizeof(name));
    if (err)
        return err;
    if (private_entry(name) || locked_entry(name))
        return -EACCES;
    if (nr == SYS_FS_CREATE)
        return fat_create(v, dir, name, arg != 0, 0);
    struct fat_entry e;
    if ((err = fat_find(v, dir, name, &e)))
        return err;
    if (nr == SYS_FS_DELETE)
        return fat_delete(v, &e);
    if ((err = user_string(other, arg, sizeof(other))))
        return err;
    if (private_entry(other) || locked_entry(other))
        return -EACCES;
    return fat_rename(v, &e, other);
}

/* --- appearance (the Settings app) ------------------------------------------- */

static int theme_out(uintptr_t out)
{
    if (user_check(out, sizeof(struct theme), 1))
        return -EFAULT;
    *(struct theme *)out = *theme_get();
    return 0;
}

static int appearance(uintptr_t out)
{
    if (user_check(out, sizeof(struct k86_appearance), 1))
        return -EFAULT;
    struct k86_appearance *a = (struct k86_appearance *)out;
    memset(a, 0, sizeof(*a));
    a->style = theme_is_light();
    a->accent = theme_accent_index();
    const char *cur = wallpaper_current();
    for (int i = 0; cur[i] && i < 31; i++)
        a->wallpaper[i] = cur[i];
    uint32_t colour;
    const char *name;
    for (int i = 0; i < K86_MAX_ACCENTS && (name = theme_accent(i, &colour)); i++) {
        for (int k = 0; name[k] && k < 11; k++)
            a->accents[i].name[k] = name[k];
        a->accents[i].colour = colour;
        a->naccents++;
    }
    a->nwallpapers = wallpaper_list(a->wallpapers, K86_MAX_WALLPAPERS);
    a->screensaver_s = (int32_t)autolock_timeout();
    return 0;
}

static int screensaver_set(uintptr_t seconds, uintptr_t preview)
{
    if (preview)                        /* the screen saver's preview: gone with it */
        return -EINVAL;
    if (seconds > 3600)
        return -EINVAL;
    autolock_set_timeout(seconds);
    if (seconds)
        kprintf("appearance: auto-lock after %u s\n", (uint32_t)seconds);
    else
        kprintf("appearance: auto-lock off\n");
    settings_save();
    return 0;
}

static int appearance_set(int style, int accent, uintptr_t uname)
{
    char name[32];
    int err = 0;
    if (uname && (err = user_string(name, uname, sizeof(name))))
        return err;
    int old_light = theme_is_light();
    theme_set(style, accent);
    if (uname)
        err = wallpaper_set(name);
    else if (theme_is_light() != old_light)
        wallpaper_refresh();                /* its light or dark variant */
    kprintf("appearance: %s, accent %s, wallpaper %s\n", theme_is_light() ? "light" : "dark",
            theme_accent(theme_accent_index(), 0),
            wallpaper_current()[0] ? wallpaper_current() : "none");
    desktop_refresh();
    wm_theme_changed();
    settings_save();
    return err;
}

static int wallpaper_thumbnail(uintptr_t uname, uintptr_t out, int w, int h)
{
    char name[32];
    if (w <= 0 || h <= 0 || w > 256 || h > 384)
        return -EINVAL;
    if (user_check(out, (uint32_t)(w * h * 4), 1))
        return -EFAULT;
    int err = user_string(name, uname, sizeof(name));
    return err ? err : wallpaper_thumb(name, (uint32_t *)out, w, h);
}

/* A picture from the app as the wallpaper: the desktop's, the lock screen's, or both. */
static int wallpaper_image_user(uintptr_t px, uintptr_t w, uintptr_t h, uintptr_t stride, uintptr_t where)
{
    if (!w || !h || w > 4096 || h > 4096 || stride < w || stride > 4096 ||
        where > (K86_WALLPAPER_DESKTOP | K86_WALLPAPER_LOCK))
        return -EINVAL;
    if (user_check(px, ((h - 1) * stride + w) * 4, 0))
        return -EFAULT;
    if (!where)
        where = K86_WALLPAPER_DESKTOP;
    if (where & K86_WALLPAPER_LOCK) {
        int err = lockscreen_set_picture((const uint32_t *)px, (int)w, (int)h, (int)stride);
        if (err)
            return err;
        settings_save_lock_picture();       /* kept for the next start */
    }
    if (where & K86_WALLPAPER_DESKTOP) {
        int err = wallpaper_set_image((const uint32_t *)px, (int)w, (int)h, (int)stride);
        if (err)
            return err;
        desktop_refresh();
        settings_save_wallpaper();
    }
    wm_theme_changed();                     /* Settings shows the change */
    return 0;
}

static void lock_clock_in(struct lock_settings *s, const struct k86_lock *k)
{
    s->clock_font = k->clock_font;
    s->clock_style = k->clock_style;
    s->clock_opacity = k->clock_opacity;
    s->clock_stretch = k->clock_stretch;
    s->clock_x = k->clock_x;
    s->clock_y = k->clock_y;
}

static int lock_settings(uintptr_t u, uintptr_t set)
{
    if (user_check(u, sizeof(struct k86_lock), !set))
        return -EFAULT;
    struct k86_lock *k = (struct k86_lock *)u;
    if (set) {
        struct lock_settings s;
        memcpy(s.wallpaper, k->wallpaper, sizeof(s.wallpaper));
        s.wallpaper[sizeof(s.wallpaper) - 1] = '\0';
        s.clock24 = k->clock24 != 0;
        s.on_wake = k->on_wake != 0;
        lock_clock_in(&s, k);
        lockscreen_configure(&s);
        const struct lock_settings *now = lockscreen_settings();
        kprintf("appearance: lock screen: wallpaper %s, %s-hour clock, lock on wake %s\n", now->wallpaper,
                now->clock24 ? "24" : "12", now->on_wake ? "yes" : "no");
        settings_save();
        return 0;
    }
    const struct lock_settings *now = lockscreen_settings();
    memset(k, 0, sizeof(*k));
    memcpy(k->wallpaper, now->wallpaper, sizeof(k->wallpaper));
    k->clock24 = now->clock24;
    k->on_wake = now->on_wake;
    k->has_picture = lockscreen_has_picture();
    k->clock_font = now->clock_font;
    k->clock_style = now->clock_style;
    k->clock_opacity = now->clock_opacity;
    k->clock_stretch = now->clock_stretch;
    k->clock_x = now->clock_x;
    k->clock_y = now->clock_y;
    return 0;
}

static int lock_preview(uintptr_t u, uintptr_t out, uintptr_t w, uintptr_t h)
{
    if (w < 1 || h < 1 || w > 2048 || h > 2048 || user_check(u, sizeof(struct k86_lock), 0) ||
        user_check(out, (uint32_t)(w * h * 4), 1))
        return -EFAULT;
    const struct k86_lock *k = (const struct k86_lock *)u;
    struct lock_settings s = *lockscreen_settings();
    memcpy(s.wallpaper, k->wallpaper, sizeof(s.wallpaper));
    s.wallpaper[sizeof(s.wallpaper) - 1] = '\0';
    lock_clock_in(&s, k);
    return lockscreen_preview(&s, (uint32_t *)out, (int)w, (int)h);
}

/* --- users (kernel/users.h) ----------------------------------------------------------------- */

static int home_out(uintptr_t out)
{
    if (user_check(out, K86_PATH_MAX, 1))
        return -EFAULT;
    settings_home((char *)out, K86_PATH_MAX);
    return settings_boot_volume();
}

static int users_out(uintptr_t out)
{
    if (user_check(out, sizeof(struct k86_users), 1))
        return -EFAULT;
    struct k86_users *u = (struct k86_users *)out;
    memset(u, 0, sizeof(*u));
    u->count = users_count();
    u->current = users_current();
    for (int i = 0; i < u->count && i < K86_USERS_MAX; i++) {
        const struct user *s = users_get(i);
        memcpy(u->user[i].name, s->name, sizeof(u->user[i].name));
        u->user[i].admin = (uint8_t)s->admin;
        u->user[i].has_password = (uint8_t)s->has_password;
        u->user[i].colour = s->colour;
    }
    return 0;
}

static int user_change(uintptr_t uc)
{
    static struct k86_user_change c;        /* copied in: the app can't change it while it's checked */
    if (user_check(uc, sizeof(c), 0))
        return -EFAULT;
    memcpy(&c, (const void *)uc, sizeof(c));
    c.name[sizeof(c.name) - 1] = c.password[sizeof(c.password) - 1] = c.auth[sizeof(c.auth) - 1] = '\0';
    int me = users_current();
    const struct user *self = users_get(me);
    int err = 0;
    if (!self)
        err = -EPERM;                       /* nobody's logged in */
    else if ((c.op == K86_USER_ADD || c.op == K86_USER_REMOVE || c.op == K86_USER_ADMIN ||
              ((c.op == K86_USER_PASSWORD || c.op == K86_USER_RENAME) && c.user != me)) && !self->admin)
        err = -EPERM;
    else if (self->has_password && !users_check(me, c.auth))
        err = -EACCES;
    if (!err) {
        switch (c.op) {
        case K86_USER_ADD:      err = users_add(c.name, c.password, c.admin); break;
        case K86_USER_PASSWORD: err = users_set_password(c.user, c.password); break;
        case K86_USER_RENAME:   err = users_rename(c.user, c.name); break;
        case K86_USER_ADMIN:    err = users_set_admin(c.user, c.admin); break;
        case K86_USER_REMOVE:   err = users_remove(c.user, c.admin); break;
        default:                err = -EINVAL; break;
        }
    }
    if (err == -EACCES)
        kprintf("users: a change refused: wrong password\n");
    else if (err)
        kprintf("users: a change refused (%s)\n", errno_name(err));
    memset(&c, 0, sizeof(c));               /* no passwords left lying about */
    return err;
}

static int fs_read(uintptr_t vol, uintptr_t upath, uintptr_t uname, uintptr_t buf, uintptr_t len)
{
    struct fat_volume *v;
    uint32_t dir;
    char name[K86_NAME_MAX];
    if (len > 32 * 1024 * 1024 || user_check(buf, len, 1))
        return -EFAULT;
    int err = resolve(vol, upath, &v, &dir);
    if (!err)
        err = user_string(name, uname, sizeof(name));
    if (!err && private_entry(name))
        err = -EACCES;
    if (err)
        return err;
    struct fat_entry e;
    if ((err = fat_find(v, dir, name, &e)))
        return err;
    if (e.is_dir)
        return -EINVAL;
    return fat_read(v, &e, 0, (void *)buf, len);
}

/* Replace a file's contents, creating it if it isn't there. */
static int fs_write(uintptr_t vol, uintptr_t upath, uintptr_t uname, uintptr_t buf, uintptr_t len)
{
    struct fat_volume *v;
    uint32_t dir;
    char name[K86_NAME_MAX];
    if (len > 32 * 1024 * 1024 || user_check(buf, len, 0))
        return -EFAULT;
    int err = resolve(vol, upath, &v, &dir);
    if (!err)
        err = user_string(name, uname, sizeof(name));
    if (!err && private_entry(name))
        err = -EACCES;
    if (err)
        return err;
    struct fat_entry e;
    err = fat_find(v, dir, name, &e);
    if (err == -ENOENT)
        err = fat_create(v, dir, name, 0, &e);
    if (err)
        return err;
    if (e.is_dir)
        return -EINVAL;
    return fat_write(v, &e, (const void *)buf, len);
}

static int hw_probe(uintptr_t out, uintptr_t max, uintptr_t flags)
{
    if (max > 1024 || user_check(out, max * (uint32_t)sizeof(struct k86_probe_item), 1))
        return -EFAULT;
    return hwprobe((struct k86_probe_item *)out, (int)max, flags);
}

/* The embedded controller's 256 bytes, read only (the hardware probe's Watch). */
static int ec_read(uintptr_t out)
{
    static uint8_t ram[256];
    if (user_check(out, sizeof(ram), 1))
        return -EFAULT;
    device_t *dev = device_find("ec0");
    if (!dev || dev->state != DEVICE_BOUND)
        return -ENODEV;
    int err = dev_ioctl(dev, EC_READ_ALL, ram);
    if (err)
        return err;
    memcpy((void *)out, ram, sizeof(ram));
    return 0;
}

/* --- networking (kernel/net.h) ---------------------------------------------------- */

static int net_status_out(uintptr_t out)
{
    if (user_check(out, sizeof(struct k86_net), 1))
        return -EFAULT;
    net_status((struct k86_net *)out);
    return 0;
}

static int net_scan_out(uintptr_t out, uintptr_t max)
{
    if (max > K86_WIFI_MAX || user_check(out, max * (uint32_t)sizeof(struct k86_wifi), 1))
        return -EFAULT;
    return net_scan((struct k86_wifi *)out, (int)max);
}

static int net_join_user(uintptr_t ussid, uintptr_t upassword)
{
    char ssid[K86_SSID_MAX], password[K86_PASSWORD];
    int err = user_string(ssid, ussid, sizeof(ssid));
    if (!err)
        err = user_string(password, upassword, sizeof(password));
    if (err)
        return err;
    if (!ssid[0])
        return -EINVAL;
    return net_join(ssid, password);
}

static int net_forget_user(uintptr_t ussid)
{
    char ssid[K86_SSID_MAX];
    int err = user_string(ssid, ussid, sizeof(ssid));
    return err ? err : net_forget(ssid);
}

/* Settings' Wi-Fi switch. Asking for Wi-Fi ends airplane mode: it was only the radio. */
static int net_wifi_user(uintptr_t on)
{
    if (on && machine_airplane()) {
        machine_set_airplane(0);
        kprintf("shell: airplane mode off (Wi-Fi switched on)\n");
    }
    return net_wifi_set(on != 0);
}

/* --- the machine (kernel/machine.h) ------------------------------------------------ */

static int machine_out(uintptr_t out)
{
    if (user_check(out, sizeof(struct k86_machine), 1))
        return -EFAULT;
    machine_status((struct k86_machine *)out);
    return 0;
}

static int time_out(uintptr_t out)
{
    device_t *rtc = device_find("rtc0");
    struct rtc_time t;
    if (user_check(out, sizeof(struct k86_time), 1))
        return -EFAULT;
    if (!rtc || rtc->state != DEVICE_BOUND || dev_read(rtc, &t, sizeof(t)) != (int)sizeof(t))
        return -ENODEV;
    *(struct k86_time *)out = (struct k86_time){ t.year, t.month, t.day, t.hour, t.minute, t.second, t.weekday };
    return 0;
}

int sys_app(uint32_t nr, uintptr_t a1, uintptr_t a2, uintptr_t a3, uintptr_t a4, uintptr_t a5)
{
    switch (nr) {
    case SYS_WINDOW_OPEN:    return window_open(a1);
    case SYS_WINDOW_PRESENT: return window_present((int)a1, (int)a2, (int)a3, (int)a4);
    case SYS_WINDOW_HEADER:  return window_header(a1);
    case SYS_FONT:           return font(a1);
    case SYS_FS_VOLUMES:     return volumes(a1, a2);
    case SYS_FS_LIST:        return fs_list(a1, a2, a3, a4);
    case SYS_FS_CREATE:
    case SYS_FS_RENAME:
    case SYS_FS_DELETE:      return fs_change(nr, a1, a2, a3, a4);
    case SYS_THEME_GET:      return theme_out(a1);
    case SYS_APPEARANCE:     return appearance(a1);
    case SYS_APPEARANCE_SET: return appearance_set((int)a1, (int)a2, a3);
    case SYS_WALLPAPER_THUMB: return wallpaper_thumbnail(a1, a2, (int)a3, (int)a4);
    case SYS_FS_READ:        return fs_read(a1, a2, a3, a4, a5);
    case SYS_FS_WRITE:       return fs_write(a1, a2, a3, a4, a5);
    case SYS_SCREENSAVER_SET: return screensaver_set(a1, a2);
    case SYS_HW_PROBE:       return hw_probe(a1, a2, a3);
    case SYS_TIMER_SET:      return lkx_set_timer(a1);
    case SYS_MEMORY:         return lkx_set_memory(a1);
    case SYS_WALLPAPER_IMAGE: return wallpaper_image_user(a1, a2, a3, a4, a5);
    case SYS_LOCK:           kprintf("shell: lock (an app)\n"); lockscreen_lock(); return 0;
    case SYS_LOCK_SETTINGS:  return lock_settings(a1, a2);
    case SYS_USERS:          return users_out(a1);
    case SYS_HOME:           return home_out(a1);
    case SYS_USER_CHANGE:    return user_change(a1);
    case SYS_EC_READ:        return ec_read(a1);
    case SYS_NET_STATUS:     return net_status_out(a1);
    case SYS_NET_SCAN:       return net_scan_out(a1, a2);
    case SYS_NET_JOIN:       return net_join_user(a1, a2);
    case SYS_NET_FORGET:     return net_forget_user(a1);
    case SYS_NET_WIFI:       return net_wifi_user(a1);
    case SYS_ICONPACK: {
        if (user_check(a1, sizeof(struct k86_iconpack), 1))
            return -EFAULT;
        struct k86_iconpack *k = (struct k86_iconpack *)a1;
        int err = 0;
        if (k->op == K86_ICONPACK_SET) {
            err = desktop_iconpack(k->index);
        } else if (k->op == K86_ICONPACK_WALLPAPER) {
            err = desktop_iconpack_wallpaper(k->index);
        } else if (k->op == K86_ICONPACK_PREVIEW) {
            k->icon[sizeof(k->icon) - 1] = '\0';
            const uint32_t *px = iconpack_preview(k->index, k->icon, K86_ICON);
            if (px)
                memcpy(k->px, px, sizeof(k->px));
            else
                err = -ENOENT;
        } else if (k->op != K86_ICONPACK_GET) {
            return -EINVAL;
        }
        k->current = iconpack_current();
        k->available = k->wallpaper = 0;
        for (int i = 0; i < K86_ICONPACKS && i < ICONPACKS; i++) {
            if (iconpack_available(i))
                k->available |= 1u << i;
            if (iconpack_has_wallpaper(i))
                k->wallpaper |= 1u << i;
            const char *t = iconpack_title(i);
            int n = 0;
            for (; t[n] && n < 15; n++)
                k->title[i][n] = t[n];
            k->title[i][n] = '\0';
        }
        return err;
    }
    case SYS_KEYLIGHT:
        if ((int)a1 >= 0 && machine_set_keylight((int)a1))
            return -EINVAL;
        return machine_keylight();
    case SYS_FAMILY_CTL:
        if (user_check(a1, sizeof(struct k86_family_ctl), 1))
            return -EFAULT;
        return famrules_ctl((struct k86_family_ctl *)a1);
    case SYS_FAMILY:
        if (user_check(a1, sizeof(struct k86_family), 1))
            return -EFAULT;
        return family_report((struct k86_family *)a1);
    case SYS_MACHINE:        return machine_out(a1);
    case SYS_BRIGHTNESS_SET: return machine_set_brightness((int)a1);
    case SYS_TIMEZONE_SET:   return famrules_on() ? -EPERM : machine_set_timezone((int)a1);
    case SYS_TOUCHPAD_SET:   return machine_set_touchpad((int)a1);
    case SYS_WINDOW_BACK:
        if (!lkx_window())
            return -EINVAL;
        wm_set_back_wanted(lkx_window(), a1 != 0);
        return 0;
    case SYS_SETUP_RUN:
        if (!setup_active())
            setup_start(0);
        return 0;
    case SYS_LOADING:
        if (!lkx_window())
            return -EINVAL;
        wm_set_loading(lkx_window(), a1 != 0);
        return 0;
    case SYS_WINDOW_BARE:
        if (!lkx_window())
            return -EINVAL;
        wm_set_bare(lkx_window(), a1 != 0);
        return 0;
    case SYS_WINDOW_KEYBOARD:
        if (!lkx_window())
            return -EINVAL;
        wm_set_keyboard_wanted(lkx_window(), a1 == K86_KEYBOARD_NUMBERS ? K86_KEYBOARD_NUMBERS : a1 != 0);
        return 0;
    case SYS_TIME:           return time_out(a1);
    case SYS_TASKS: {
        int max = (int)a2 > K86_TASKS_MAX ? K86_TASKS_MAX : (int)a2;
        if (max < 0 || user_check(a1, (uint32_t)max * sizeof(struct k86_task), 1) ||
            user_check(a3, sizeof(struct k86_meminfo), 1))
            return -EFAULT;
        return lkx_tasks((struct k86_task *)a1, max, (struct k86_meminfo *)a3);
    }
    case SYS_TASK_STOP:      return lkx_task_stop((int32_t)a1);
    case SYS_TASK_ICON:
        if (user_check(a2, K86_ICON * K86_ICON * 4, 1))
            return -EFAULT;
        return lkx_task_icon((int32_t)a1, (uint32_t *)a2);
    case SYS_LOCK_PREVIEW:   return lock_preview(a1, a2, a3, a4);
    case SYS_APP_OPEN: {
        char name[64];
        int err = user_string(name, a1, sizeof(name));
        if (err)
            return err;
        return desktop_open_later(name) ? -ENOENT : 0;
    }
    case SYS_OPEN_WITH: {
        static struct k86_open_request r;   /* copied in: the app can't change it afterwards */
        char name[64];
        int err = user_string(name, a1, sizeof(name));
        if (err)
            return err;
        if (user_check(a2, sizeof(r), 0))
            return -EFAULT;
        memcpy(&r, (const void *)a2, sizeof(r));
        r.dir[sizeof(r.dir) - 1] = r.name[sizeof(r.name) - 1] = '\0';
        return desktop_open_with(name, &r) ? -ENOENT : 0;
    }
    case SYS_TAKE_OPEN:
        if (!lkx_window())
            return -EINVAL;
        if (user_check(a1, sizeof(struct k86_open_request), 1))
            return -EFAULT;
        return desktop_take_open(wm_owner(lkx_window()), (struct k86_open_request *)a1) ? -ENOENT : 0;
    case SYS_NOTIFY: {
        char title[K86_NOTE_TITLE], body[K86_NOTE_BODY];
        int err;
        if (!lkx_window())
            return -EINVAL;
        if ((err = user_string(title, a1, sizeof(title))) || (err = user_string(body, a2, sizeof(body))))
            return err;
        desktop_notify(wm_owner(lkx_window()), title, body);
        return 0;
    }
#ifdef LKX_CONNEKT
    case SYS_CONNEKT: {
        struct wm_window *w = lkx_window();
        if (!w || user_check(a1, sizeof(struct k86_connekt), 1))
            return -EFAULT;
        return connekthost_call((struct k86_connekt *)a1, wm_owner(w));
    }
#endif
    default:                 return -ENOSYS;
    }
}

/* LiteKern Go: the phone's drive for a PC on the USB cable (platform/drive.h):
 * the shell's side. One client, lkx-drivefs, root's only. It runs in the
 * shell's own loop, so a request never runs at the same time as an app's file
 * call: the drive keeps its one writer. */
#define _GNU_SOURCE             /* accept4 */
#include "platform/drive.h"
#include "kernel/errno.h"
#include "kernel/fat32.h"
#include "kernel/lockscreen.h"
#include "kernel/printk.h"
#include "kernel/settings.h"
#include "kernel/storage.h"
#include "kernel/users.h"

#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

/* Linux's numbers that kernel/errno.h doesn't have. */
#define EXDEV_          18
#define EFBIG_          27
#define ENOTEMPTY_      39

#define SYSTEM_FOLDER   "LiteKern"      /* kernel/settings.c's FOLDER */
#define BURST           32              /* requests in a row before the desktop's turn */

static int listener = -1, client = -1;

/* --- the drive ------------------------------------------------------------------------------- */

/* With a PIN or password, nothing while the phone is locked. */
static int locked(void)
{
    return users_need_login() && lockscreen_active();
}

static int lower(int c)
{
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

static int same_name(const char *a, const char *b)
{
    while (*a && lower(*a) == lower(*b))
        a++, b++;
    return !*a && !*b;
}

/* May the PC see `name` in the folder `parent` ("" is the root)? */
static int hidden(const char *parent, const char *name)
{
    if (!*parent && same_name(name, SYSTEM_FOLDER))
        return 1;
    char full[DRIVE_PATH_MAX + DRIVE_NAME_MAX + 2];
    size_t n = strlen(parent), m = strlen(name);
    memcpy(full, parent, n);
    full[n] = '/';
    memcpy(full + n + 1, name, m + 1);
    return settings_private(full);
}

struct found {
    struct fat_volume *v;
    uint32_t dir;                       /* the folder it is (or would be) in */
    char leaf[DRIVE_NAME_MAX];          /* its name, as asked for; "" for the root */
    struct fat_entry e;                 /* if exists */
    int exists, root;
};

/* Walk to `path` ("/Documents/a.txt"). 0 when the folders on the way are there
 * (f->exists says whether the last part is), else a negative error. */
static int walk(const char *path, struct found *f)
{
    int vol = settings_boot_volume();
    struct storage *s = vol < 0 ? 0 : storage_get(vol);
    if (!s)
        return -ENODEV;
    memset(f, 0, sizeof(*f));
    f->v = &s->fat;
    f->dir = fat_root(f->v);
    if (path[0] != '/')
        return -EINVAL;
    char parent[DRIVE_PATH_MAX] = "";   /* the canonical path of f->dir */
    const char *p = path;
    while (*p == '/')
        p++;
    if (!*p) {
        f->root = f->exists = 1;
        return 0;
    }
    for (;;) {
        const char *slash = strchr(p, '/');
        size_t n = slash ? (size_t)(slash - p) : strlen(p);
        if (!n || n >= DRIVE_NAME_MAX)
            return -EINVAL;
        memcpy(f->leaf, p, n);
        f->leaf[n] = 0;
        if (!strcmp(f->leaf, ".") || !strcmp(f->leaf, ".."))
            return -EINVAL;
        int err = fat_find(f->v, f->dir, f->leaf, &f->e);
        if (err && err != -ENOENT)
            return err;
        /* judged by the name on the disk, whatever way it was asked for */
        const char *real = err ? f->leaf : f->e.name;
        if (hidden(parent, real))
            return -EACCES;
        if (!slash) {
            f->exists = !err;
            return 0;
        }
        if (err)
            return err;
        if (!f->e.is_dir)
            return -EINVAL;
        f->dir = f->e.cluster;
        size_t at = strlen(parent);
        if (at + 1 + strlen(real) >= sizeof(parent))
            return -EINVAL;
        parent[at] = '/';
        strcpy(parent + at + 1, real);
        p = slash + 1;
    }
}

static void entry_out(struct drive_entry *d, const struct fat_entry *e)
{
    memset(d, 0, sizeof(*d));
    memcpy(d->name, e->name, strnlen(e->name, sizeof(d->name) - 1));      /* the rest is 0 */
    d->size = e->size;
    d->date = e->date;
    d->time = e->time;
    d->is_dir = (uint8_t)(e->is_dir != 0);
}

struct lister {
    struct drive_entry *out;
    int n, hidden_system;
    const char *parent;
};

static int list_fn(void *ctx, const struct fat_entry *e)
{
    struct lister *l = ctx;
    if (l->n < DRIVE_LIST_MAX && !hidden(l->parent, e->name))
        entry_out(&l->out[l->n++], e);
    return 0;
}

static int count_fn(void *ctx, const struct fat_entry *e)
{
    (void)e;
    ++*(int *)ctx;
    return 1;
}

/* One request: the reply's value; its bytes in *out (malloc'd), *out_len. */
static int serve(const struct drive_request *q, const char *path, const char *path2,
                 const uint8_t *data, uint8_t **out, uint32_t *out_len)
{
    if (locked())
        return -EACCES;
    if (q->op == DRIVE_STATFS) {
        int vol = settings_boot_volume();
        struct storage *s = vol < 0 ? 0 : storage_get(vol);
        struct drive_space *sp = s ? calloc(1, sizeof(*sp)) : 0;
        if (!sp)
            return -ENODEV;
        sp->total = (uint64_t)s->fat.clusters * s->fat.sec_per_clus * 512;
        sp->free = fat_free_bytes(&s->fat);
        *out = (uint8_t *)sp;
        *out_len = sizeof(*sp);
        return 0;
    }
    struct found f;
    int err = walk(path, &f);
    if (err)
        return err;
    switch (q->op) {
    case DRIVE_STAT: {
        if (!f.exists)
            return -ENOENT;
        struct drive_entry *d = calloc(1, sizeof(*d));
        if (!d)
            return -ENOMEM;
        if (f.root)
            d->is_dir = 1;
        else
            entry_out(d, &f.e);
        *out = (uint8_t *)d;
        *out_len = sizeof(*d);
        return 0;
    }
    case DRIVE_LIST: {
        if (!f.exists)
            return -ENOENT;
        if (!f.root && !f.e.is_dir)
            return -EINVAL;
        char parent[DRIVE_PATH_MAX];
        size_t n = strlen(path);
        while (n && path[n - 1] == '/')
            n--;
        if (n >= sizeof(parent))
            return -EINVAL;
        memcpy(parent, path, n);
        parent[n] = 0;
        struct lister l = { calloc(DRIVE_LIST_MAX, sizeof(struct drive_entry)), 0, 0, parent };
        if (!l.out)
            return -ENOMEM;
        err = fat_list(f.v, f.root ? fat_root(f.v) : f.e.cluster, list_fn, &l);
        if (err < 0) {
            free(l.out);
            return err;
        }
        *out = (uint8_t *)l.out;
        *out_len = (uint32_t)l.n * sizeof(struct drive_entry);
        return l.n;
    }
    case DRIVE_READ: {
        if (!f.exists || f.root)
            return f.root ? -EINVAL : -ENOENT;
        uint32_t len = q->length > DRIVE_FILE_MAX ? DRIVE_FILE_MAX : q->length;
        uint8_t *buf = malloc(len ? len : 1);
        if (!buf)
            return -ENOMEM;
        int got = fat_read(f.v, &f.e, q->offset, buf, len);
        if (got < 0) {
            free(buf);
            return got;
        }
        *out = buf;
        *out_len = (uint32_t)got;
        return got;
    }
    case DRIVE_WRITE:
        if (f.root || (f.exists && f.e.is_dir))
            return -EINVAL;
        if (!f.exists && (err = fat_create(f.v, f.dir, f.leaf, 0, &f.e)))
            return err;
        err = fat_write(f.v, &f.e, data, q->length);
        if (!err)
            kprintf("drive: a file written from the PC (%u bytes)\n", q->length);
        return err;
    case DRIVE_CREATE:
    case DRIVE_MKDIR:
        if (f.exists)
            return -EEXIST;
        return fat_create(f.v, f.dir, f.leaf, q->op == DRIVE_MKDIR, &f.e);
    case DRIVE_UNLINK:
    case DRIVE_RMDIR: {
        if (!f.exists)
            return -ENOENT;
        if (f.root)
            return -EINVAL;
        if (!f.e.is_dir != (q->op == DRIVE_UNLINK))
            return -EINVAL;
        if (q->op == DRIVE_RMDIR) {     /* fat_delete would take everything in it */
            int n = 0;
            err = fat_list(f.v, f.e.cluster, count_fn, &n);
            if (err < 0)
                return err;
            if (n)
                return -ENOTEMPTY_;
        }
        err = fat_delete(f.v, &f.e);
        if (!err)
            kprintf("drive: deleted from the PC\n");
        return err;
    }
    case DRIVE_RENAME: {
        if (!f.exists || f.root)
            return f.root ? -EINVAL : -ENOENT;
        struct found to;
        if ((err = walk(path2, &to)))
            return err;
        if (to.root)
            return -EINVAL;
        if (to.dir != f.dir)
            return -EXDEV_;             /* fat32.c renames within a folder: the caller copies */
        if (fat_bad_name(to.leaf))
            return -EINVAL;
        if (to.exists && to.e.slot != f.e.slot) {      /* over another file, as rename() does */
            if (to.e.is_dir || f.e.is_dir)
                return -EEXIST;
            if ((err = fat_delete(to.v, &to.e)))
                return err;
            if ((err = fat_find(f.v, f.dir, f.leaf, &f.e)))
                return err;
        }
        return fat_rename(f.v, &f.e, to.leaf);
    }
    default:
        return -ENOSYS;
    }
}

/* --- the socket ------------------------------------------------------------------------------ */

void drive_init(void)
{
    const char *path = getenv("LKX_DRIVE_SOCKET");
    if (!path)
        path = getenv("LKX_TARGET") ? DRIVE_SOCKET : 0;
    if (!path)
        return;
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    if (strlen(path) >= sizeof(a.sun_path))
        return;
    strcpy(a.sun_path, path);
    listener = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (listener < 0)
        return;
    unlink(path);
    mode_t was = umask(0177);           /* root's only */
    int bad = bind(listener, (struct sockaddr *)&a, sizeof(a)) || listen(listener, 2);
    umask(was);
    if (bad) {
        close(listener);
        listener = -1;
        kprintf("drive: couldn't listen for the USB drive\n");
        return;
    }
    kprintf("drive: ready for the USB file transfer\n");
}

static void drop(void)
{
    close(client);
    client = -1;
}

static int take(void *buf, size_t n)
{
    uint8_t *b = buf;
    while (n) {
        ssize_t k = recv(client, b, n, 0);
        if (k <= 0)
            return -1;
        b += k;
        n -= (size_t)k;
    }
    return 0;
}

static int give(const void *buf, size_t n)
{
    const uint8_t *b = buf;
    while (n) {
        ssize_t k = send(client, b, n, MSG_NOSIGNAL);
        if (k <= 0)
            return -1;
        b += k;
        n -= (size_t)k;
    }
    return 0;
}

static int one_request(void)
{
    struct drive_request q;
    char path[DRIVE_PATH_MAX], path2[DRIVE_PATH_MAX];
    if (take(&q, sizeof(q)) || q.magic != DRIVE_MAGIC || q.path_len >= sizeof(path) ||
        q.path2_len >= sizeof(path2) || (q.op == DRIVE_WRITE && q.length > DRIVE_FILE_MAX) ||
        take(path, q.path_len) || take(path2, q.path2_len))
        return -1;
    path[q.path_len] = path2[q.path2_len] = 0;
    uint8_t *data = 0, *out = 0;
    if (q.op == DRIVE_WRITE) {
        data = malloc(q.length ? q.length : 1);
        if (!data || take(data, q.length)) {
            free(data);
            return -1;
        }
    }
    uint32_t out_len = 0;
    struct drive_reply r = { serve(&q, path, path2, data, &out, &out_len), 0 };
    r.len = out_len;
    int bad = give(&r, sizeof(r)) || give(out, out_len);
    free(data);
    free(out);
    return bad ? -1 : 0;
}

int drive_schedule(void)
{
    if (listener < 0)
        return 0;
    int fd = accept4(listener, 0, 0, SOCK_CLOEXEC);
    if (fd >= 0) {
        if (client >= 0)
            drop();
        client = fd;
        /* a client that stalls half way mustn't stop the phone */
        struct timeval t = { 3, 0 };
        setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof(t));
        setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, &t, sizeof(t));
    }
    int done = 0;
    while (client >= 0 && done < BURST) {
        struct pollfd p = { client, POLLIN, 0 };
        /* the next one of a copy is usually only a moment behind */
        if (poll(&p, 1, done ? 2 : 0) <= 0)
            break;
        if (one_request())
            drop();
        else
            done++;
    }
    return done;
}

int drive_fds(struct pollfd *out, int max)
{
    int n = 0;
    if (listener >= 0 && n < max)
        out[n++] = (struct pollfd){ listener, POLLIN, 0 };
    if (client >= 0 && n < max)
        out[n++] = (struct pollfd){ client, POLLIN, 0 };
    return n;
}

/* lkx-drivefs: the phone's drive as a Linux folder (FUSE), for the USB file
 * transfer. Every request goes to lkx-shell over its socket (platform/drive.h):
 * the shell is the one that reads and writes the drive.
 *
 *   lkx-drivefs SOCKET FOLDER        mounts FOLDER and serves it until unmounted
 *
 * No libfuse: the kernel's protocol (linux/fuse.h) on /dev/fuse, one request at
 * a time. The drive's FAT32 code replaces a file whole, so a file being written
 * is kept in memory and sent when it's closed (or synced). If anything about it
 * fails, it isn't sent: a new file is removed, an old one stays as it was. */
#define _GNU_SOURCE
#define LKX_DRIVE_CLIENT
#include "platform/drive.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/fuse.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mount.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define MAX_IO      (128u * 1024)
#define REQ_BUF     (MAX_IO + 8192)

static const char *sock_path;
static int sock = -1, fuse_fd = -1;

/* --- talking to the shell -------------------------------------------------------------------- */

static void hang_up(void)
{
    if (sock >= 0)
        close(sock);
    sock = -1;
}

static int connect_shell(void)
{
    if (sock >= 0)
        return 0;
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(a.sun_path, sizeof(a.sun_path), "%s", sock_path);
    sock = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (sock < 0 || connect(sock, (struct sockaddr *)&a, sizeof(a))) {
        hang_up();
        return -1;
    }
    struct timeval t = { 30, 0 };
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof(t));
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &t, sizeof(t));
    return 0;
}

static int sock_all(void *buf, size_t n, int sending)
{
    uint8_t *b = buf;
    while (n) {
        ssize_t k = sending ? send(sock, b, n, MSG_NOSIGNAL) : recv(sock, b, n, 0);
        if (k <= 0)
            return -1;
        b += k;
        n -= (size_t)k;
    }
    return 0;
}

/* One request. The reply's bytes come back malloc'd in *out. */
static int ask(int op, const char *path, const char *path2, uint32_t offset, uint32_t length,
               const void *data, void **out, uint32_t *out_len)
{
    if (out)
        *out = 0;
    if (out_len)
        *out_len = 0;
    struct drive_request q = { DRIVE_MAGIC, (uint32_t)op, offset, length,
                               (uint16_t)strlen(path), (uint16_t)(path2 ? strlen(path2) : 0) };
    struct drive_reply r;
    if (connect_shell() || sock_all(&q, sizeof(q), 1) || sock_all((void *)path, q.path_len, 1) ||
        sock_all((void *)(path2 ? path2 : ""), q.path2_len, 1) ||
        (op == DRIVE_WRITE && sock_all((void *)data, length, 1)) || sock_all(&r, sizeof(r), 0) ||
        r.len > DRIVE_FILE_MAX) {
        hang_up();
        return -EIO;
    }
    uint8_t *got = malloc(r.len + 1);
    if (!got || sock_all(got, r.len, 0)) {
        free(got);
        hang_up();
        return -EIO;
    }
    if (out_len)
        *out_len = r.len;
    if (out)
        *out = got;
    else
        free(got);
    return r.ret;
}

/* --- the names the kernel knows: a node for each, with its parent ---------------------------- */

struct node {
    uint64_t parent;
    char name[DRIVE_NAME_MAX];
    uint64_t lookups;
    int used, gone;
};

static struct node *nodes;
static size_t nnodes;

static struct node *node_of(uint64_t id)
{
    return id && id <= nnodes && nodes[id - 1].used ? &nodes[id - 1] : 0;
}

/* The path of a node, or of `leaf` in it. 0, or a negative errno. */
static int path_of(uint64_t id, const char *leaf, char *out)
{
    const char *part[64];
    int n = 0;
    if (leaf)
        part[n++] = leaf;
    while (id != FUSE_ROOT_ID) {
        struct node *d = node_of(id);
        if (!d || d->gone || n >= 64)
            return -ENOENT;
        part[n++] = d->name;
        id = d->parent;
    }
    size_t at = 0;
    while (n--) {
        size_t len = strlen(part[n]);
        if (at + len + 2 > DRIVE_PATH_MAX)
            return -ENAMETOOLONG;
        out[at++] = '/';
        memcpy(out + at, part[n], len);
        at += len;
    }
    if (!at)
        out[at++] = '/';
    out[at] = 0;
    return 0;
}

/* FAT's names ignore case: so does finding the node. */
static uint64_t find_node(uint64_t parent, const char *name)
{
    for (size_t i = 1; i < nnodes; i++)
        if (nodes[i].used && !nodes[i].gone && nodes[i].parent == parent && !strcasecmp(nodes[i].name, name))
            return i + 1;
    return 0;
}

static uint64_t get_node(uint64_t parent, const char *name)
{
    uint64_t id = find_node(parent, name);
    if (id) {
        snprintf(nodes[id - 1].name, DRIVE_NAME_MAX, "%s", name);
        return id;
    }
    size_t i = 1;
    while (i < nnodes && nodes[i].used)
        i++;
    if (i == nnodes) {
        size_t more = nnodes * 2;
        struct node *p = realloc(nodes, more * sizeof(*p));
        if (!p)
            return 0;
        memset(p + nnodes, 0, (more - nnodes) * sizeof(*p));
        nodes = p;
        nnodes = more;
    }
    memset(&nodes[i], 0, sizeof(nodes[i]));
    nodes[i].used = 1;
    nodes[i].parent = parent;
    snprintf(nodes[i].name, DRIVE_NAME_MAX, "%s", name);
    return i + 1;
}

/* --- open files ------------------------------------------------------------------------------ */

struct open_file {
    int used;
    uint64_t node;
    int loaded, dirty, failed;
    int made;                   /* made by this open: removed if its bytes can't be saved */
    uint8_t *data;
    uint32_t size, cap;
};

struct open_dir {
    int used;
    struct drive_entry *e;
    int n;
};

#define MAX_OPEN 64
static struct open_file files[MAX_OPEN];
static struct open_dir dirs[MAX_OPEN];

static struct open_file *file_of(uint64_t fh)
{
    return fh && fh <= MAX_OPEN && files[fh - 1].used ? &files[fh - 1] : 0;
}

/* The open copy of a node that has the newest bytes, if any. */
static struct open_file *newest(uint64_t node)
{
    for (int i = 0; i < MAX_OPEN; i++)
        if (files[i].used && files[i].node == node && files[i].dirty)
            return &files[i];
    return 0;
}

static int open_new(uint64_t node)
{
    for (int i = 0; i < MAX_OPEN; i++)
        if (!files[i].used) {
            memset(&files[i], 0, sizeof(files[i]));
            files[i].used = 1;
            files[i].node = node;
            return i + 1;
        }
    return 0;
}

static int room(struct open_file *f, uint64_t size)
{
    if (size > DRIVE_FILE_MAX)
        return -EFBIG;
    if (size <= f->cap)
        return 0;
    uint64_t cap = f->cap ? f->cap : MAX_IO;
    while (cap < size)
        cap *= 2;
    if (cap > DRIVE_FILE_MAX)
        cap = DRIVE_FILE_MAX;
    uint8_t *p = realloc(f->data, cap);
    if (!p)
        return -ENOMEM;
    f->data = p;
    f->cap = (uint32_t)cap;
    return 0;
}

/* The whole file into the open copy, before changing it. */
static int load(struct open_file *f)
{
    if (f->loaded)
        return 0;
    char path[DRIVE_PATH_MAX];
    int err = path_of(f->node, 0, path);
    if (err)
        return err;
    void *st;
    err = ask(DRIVE_STAT, path, 0, 0, 0, 0, &st, 0);
    if (err < 0) {
        free(st);
        return err;
    }
    uint32_t size = ((struct drive_entry *)st)->size;
    free(st);
    if ((err = room(f, size)))
        return err;
    if (size) {
        void *got;
        uint32_t len;
        err = ask(DRIVE_READ, path, 0, 0, size, 0, &got, &len);
        if (err < 0 || len != size) {
            free(got);
            return err < 0 ? err : -EIO;
        }
        memcpy(f->data, got, len);
        free(got);
    }
    f->size = size;
    f->loaded = 1;
    return 0;
}

static int save(struct open_file *f)
{
    if (!f->dirty || f->failed)
        return f->failed;
    char path[DRIVE_PATH_MAX];
    int err = path_of(f->node, 0, path);
    if (err == -ENOENT) {               /* deleted while open: nothing to save */
        f->dirty = 0;
        return 0;
    }
    if (!err)
        err = ask(DRIVE_WRITE, path, 0, 0, f->size, f->data, 0, 0);
    if (err < 0) {
        f->failed = err;
        return err;
    }
    f->dirty = 0;
    f->made = 0;
    return 0;
}

static void close_file(struct open_file *f)
{
    save(f);
    if (f->failed && f->made) {         /* better missing than looking copied */
        char path[DRIVE_PATH_MAX];
        if (!path_of(f->node, 0, path))
            ask(DRIVE_UNLINK, path, 0, 0, 0, 0, 0, 0);
    }
    free(f->data);
    memset(f, 0, sizeof(*f));
}

/* --- replies --------------------------------------------------------------------------------- */

static void answer(uint64_t unique, int error, const void *data, size_t len)
{
    struct fuse_out_header h = { (uint32_t)(sizeof(h) + (error ? 0 : len)), error, unique };
    struct iovec v[2] = { { &h, sizeof(h) }, { (void *)data, error ? 0 : len } };
    if (writev(fuse_fd, v, 2) < 0 && errno != ENOENT)       /* ENOENT: the caller gave up */
        perror("lkx-drivefs: reply");
}

static time_t unix_time(uint16_t date, uint16_t when)
{
    struct tm t = { .tm_year = (date >> 9) + 80, .tm_mon = ((date >> 5) & 15) - 1, .tm_mday = date & 31,
                    .tm_hour = when >> 11, .tm_min = (when >> 5) & 63, .tm_sec = (when & 31) * 2,
                    .tm_isdst = -1 };
    return date ? mktime(&t) : 0;
}

static void fill_attr(struct fuse_attr *a, uint64_t id, const struct drive_entry *e)
{
    memset(a, 0, sizeof(*a));
    a->ino = id;
    a->mode = e->is_dir ? S_IFDIR | 0755 : S_IFREG | 0644;
    a->nlink = e->is_dir ? 2 : 1;
    struct open_file *f = newest(id);
    a->size = e->is_dir ? 4096 : f ? f->size : e->size;
    a->blocks = (a->size + 511) / 512;
    a->blksize = 4096;
    a->uid = getuid();
    a->gid = getgid();
    a->atime = a->mtime = a->ctime = (uint64_t)unix_time(e->date, e->time);
}

static int stat_node(uint64_t id, struct drive_entry *e)
{
    char path[DRIVE_PATH_MAX];
    int err = path_of(id, 0, path);
    if (err)
        return err;
    void *got;
    uint32_t len;
    err = ask(DRIVE_STAT, path, 0, 0, 0, 0, &got, &len);
    if (err >= 0 && len == sizeof(*e)) {
        memcpy(e, got, len);
        err = 0;
    } else if (err >= 0) {
        err = -EIO;
    }
    free(got);
    /* locked, or the shell isn't up: the folder itself is still there, and empty */
    if (err && id == FUSE_ROOT_ID) {
        memset(e, 0, sizeof(*e));
        e->is_dir = 1;
        err = 0;
    }
    return err;
}

static void reply_attr(uint64_t unique, uint64_t id)
{
    struct drive_entry e;
    int err = stat_node(id, &e);
    if (err) {
        answer(unique, err, 0, 0);
        return;
    }
    struct fuse_attr_out o;
    memset(&o, 0, sizeof(o));           /* valid for no time: the phone changes files too */
    fill_attr(&o.attr, id, &e);
    answer(unique, 0, &o, sizeof(o));
}

/* An entry for `name` in `parent`; 0 and *o, or a negative errno. */
static int make_entry(uint64_t parent, const char *name, struct fuse_entry_out *o)
{
    if (strlen(name) >= DRIVE_NAME_MAX)
        return -ENAMETOOLONG;
    char path[DRIVE_PATH_MAX];
    int err = path_of(parent, name, path);
    if (err)
        return err;
    void *got;
    uint32_t len;
    err = ask(DRIVE_STAT, path, 0, 0, 0, 0, &got, &len);
    if (err < 0 || len != sizeof(struct drive_entry)) {
        free(got);
        return err < 0 ? err : -EIO;
    }
    struct drive_entry e = *(struct drive_entry *)got;
    free(got);
    uint64_t id = get_node(parent, e.name);
    if (!id)
        return -ENOMEM;
    nodes[id - 1].lookups++;
    memset(o, 0, sizeof(*o));
    o->nodeid = id;
    fill_attr(&o->attr, id, &e);
    return 0;
}

static void forget(uint64_t id, uint64_t count)
{
    struct node *d = node_of(id);
    if (!d || id == FUSE_ROOT_ID)
        return;
    d->lookups = d->lookups > count ? d->lookups - count : 0;
    if (!d->lookups)
        d->used = 0;
}

/* --- the requests ---------------------------------------------------------------------------- */

static void do_rename(uint64_t unique, uint64_t parent, uint64_t newdir, const char *from, const char *to)
{
    char a[DRIVE_PATH_MAX], b[DRIVE_PATH_MAX];
    int err = path_of(parent, from, a);
    if (!err)
        err = path_of(newdir, to, b);
    if (!err && strlen(to) >= DRIVE_NAME_MAX)
        err = -ENAMETOOLONG;
    if (!err) {
        err = ask(DRIVE_RENAME, a, b, 0, 0, 0, 0, 0);
        if (err > 0)
            err = 0;
    }
    if (!err) {
        uint64_t id = find_node(parent, from), over = find_node(newdir, to);
        if (over && over != id)
            nodes[over - 1].gone = 1;
        if (id) {
            nodes[id - 1].parent = newdir;
            snprintf(nodes[id - 1].name, DRIVE_NAME_MAX, "%s", to);
        }
    }
    answer(unique, err, 0, 0);
}

static void do_setattr(uint64_t unique, uint64_t id, const struct fuse_setattr_in *in)
{
    if (in->valid & FATTR_SIZE) {
        struct open_file *f = in->valid & FATTR_FH ? file_of(in->fh) : 0;
        for (int i = 0; i < MAX_OPEN && !f; i++)
            if (files[i].used && files[i].node == id)
                f = &files[i];
        int temp = 0, err = 0;
        if (!f) {                       /* truncate(): open, change, save */
            temp = open_new(id);
            f = file_of((uint64_t)temp);
            if (!f)
                err = -ENFILE;
        }
        if (!err && !in->size)
            f->loaded = 1, f->size = 0;
        if (!err)
            err = load(f);
        if (!err)
            err = room(f, in->size);
        if (!err) {
            if (in->size > f->size)
                memset(f->data + f->size, 0, in->size - f->size);
            f->size = (uint32_t)in->size;
            f->dirty = 1;
            if (temp)
                err = save(f);
        }
        if (temp && f) {
            f->dirty = 0;
            close_file(f);
        }
        if (err) {
            answer(unique, err, 0, 0);
            return;
        }
    }
    reply_attr(unique, id);             /* times, owners and modes: FAT keeps none of ours */
}

static void do_readdir(uint64_t unique, uint64_t node, const struct fuse_read_in *in)
{
    if (!in->fh || in->fh > MAX_OPEN || !dirs[in->fh - 1].used) {
        answer(unique, -EBADF, 0, 0);
        return;
    }
    struct open_dir *d = &dirs[in->fh - 1];
    static uint8_t out[MAX_IO];
    size_t at = 0, max = in->size < sizeof(out) ? in->size : sizeof(out);
    for (uint64_t i = in->offset; i < (uint64_t)d->n + 2; i++) {
        const char *name = i == 0 ? "." : i == 1 ? ".." : d->e[i - 2].name;
        size_t len = strlen(name), need = FUSE_DIRENT_ALIGN(FUSE_NAME_OFFSET + len);
        if (at + need > max)
            break;
        struct fuse_dirent *e = (struct fuse_dirent *)(out + at);
        memset(e, 0, need);
        e->ino = i < 2 ? node : 0xffffffffu;
        e->off = i + 1;
        e->namelen = (uint32_t)len;
        e->type = i < 2 || d->e[i - 2].is_dir ? 4 /* DT_DIR */ : 8 /* DT_REG */;
        memcpy(e->name, name, len);
        at += need;
    }
    answer(unique, 0, out, at);
}

static void handle(const struct fuse_in_header *h, const uint8_t *arg)
{
    uint64_t u = h->unique, node = h->nodeid;
    char path[DRIVE_PATH_MAX];
    int err = 0;
    switch (h->opcode) {
    case FUSE_INIT: {
        const struct fuse_init_in *in = (const void *)arg;
        struct fuse_init_out o;
        memset(&o, 0, sizeof(o));
        o.major = FUSE_KERNEL_VERSION;
        o.minor = in->minor < FUSE_KERNEL_MINOR_VERSION ? in->minor : FUSE_KERNEL_MINOR_VERSION;
        o.max_readahead = in->max_readahead;
        o.flags = in->flags & FUSE_BIG_WRITES;
        o.max_write = MAX_IO;
        o.max_background = 4;
        o.congestion_threshold = 3;
        o.time_gran = 1000000000;
        answer(u, 0, &o, sizeof(o));
        return;
    }
    case FUSE_LOOKUP: {
        struct fuse_entry_out o;
        err = make_entry(node, (const char *)arg, &o);
        answer(u, err, &o, sizeof(o));
        return;
    }
    case FUSE_FORGET:
        forget(node, ((const struct fuse_forget_in *)arg)->nlookup);
        return;                         /* no reply */
    case FUSE_BATCH_FORGET: {
        const struct fuse_batch_forget_in *in = (const void *)arg;
        const struct fuse_forget_one *one = (const void *)(arg + sizeof(*in));
        for (uint32_t i = 0; i < in->count; i++)
            forget(one[i].nodeid, one[i].nlookup);
        return;
    }
    case FUSE_INTERRUPT:
        return;
    case FUSE_GETATTR:
        reply_attr(u, node);
        return;
    case FUSE_SETATTR:
        do_setattr(u, node, (const void *)arg);
        return;
    case FUSE_OPENDIR: {
        int i = 0;
        while (i < MAX_OPEN && dirs[i].used)
            i++;
        if (i == MAX_OPEN) {
            answer(u, -ENFILE, 0, 0);
            return;
        }
        void *got = 0;
        uint32_t len = 0;
        err = path_of(node, 0, path);
        if (!err)
            err = ask(DRIVE_LIST, path, 0, 0, 0, 0, &got, &len);
        if (err < 0) {
            free(got);
            answer(u, err, 0, 0);
            return;
        }
        dirs[i] = (struct open_dir){ 1, got, (int)(len / sizeof(struct drive_entry)) };
        for (int k = 0; k < dirs[i].n; k++)
            dirs[i].e[k].name[DRIVE_NAME_MAX - 1] = 0;
        struct fuse_open_out o = { .fh = (uint64_t)i + 1 };
        answer(u, 0, &o, sizeof(o));
        return;
    }
    case FUSE_READDIR:
        do_readdir(u, node, (const void *)arg);
        return;
    case FUSE_RELEASEDIR: {
        uint64_t fh = ((const struct fuse_release_in *)arg)->fh;
        if (fh && fh <= MAX_OPEN) {
            free(dirs[fh - 1].e);
            dirs[fh - 1] = (struct open_dir){ 0 };
        }
        answer(u, 0, 0, 0);
        return;
    }
    case FUSE_OPEN: {
        int fh = open_new(node);
        if (!fh) {
            answer(u, -ENFILE, 0, 0);
            return;
        }
        struct fuse_open_out o = { .fh = (uint64_t)fh };
        answer(u, 0, &o, sizeof(o));
        return;
    }
    case FUSE_CREATE: {
        const struct fuse_create_in *in = (const void *)arg;
        const char *name = (const char *)(arg + sizeof(*in));
        struct {
            struct fuse_entry_out e;
            struct fuse_open_out o;
        } out;
        memset(&out, 0, sizeof(out));
        err = strlen(name) >= DRIVE_NAME_MAX ? -ENAMETOOLONG : path_of(node, name, path);
        int made = 0;
        if (!err) {
            err = ask(DRIVE_CREATE, path, 0, 0, 0, 0, 0, 0);
            made = err >= 0;
            if (err > 0 || (err == -EEXIST && !(in->flags & O_EXCL)))
                err = 0;
        }
        if (!err)
            err = make_entry(node, name, &out.e);
        int fh = err ? 0 : open_new(out.e.nodeid);
        if (!err && !fh)
            err = -ENFILE;
        if (!err) {
            files[fh - 1].made = made;
            if (made || (in->flags & O_TRUNC)) {
                files[fh - 1].loaded = 1;
                files[fh - 1].dirty = !made;
            }
            out.o.fh = (uint64_t)fh;
        }
        answer(u, err, &out, sizeof(out));
        return;
    }
    case FUSE_READ: {
        const struct fuse_read_in *in = (const void *)arg;
        struct open_file *f = newest(node);
        if (f) {
            uint64_t left = in->offset < f->size ? f->size - in->offset : 0;
            answer(u, 0, f->data + (left ? in->offset : 0), left < in->size ? left : in->size);
            return;
        }
        void *got = 0;
        uint32_t len = 0;
        err = path_of(node, 0, path);
        if (!err && in->offset < DRIVE_FILE_MAX * 8ull)
            err = ask(DRIVE_READ, path, 0, (uint32_t)in->offset, in->size, 0, &got, &len);
        answer(u, err < 0 ? err : 0, got, len);
        free(got);
        return;
    }
    case FUSE_WRITE: {
        const struct fuse_write_in *in = (const void *)arg;
        struct open_file *f = file_of(in->fh);
        if (!f) {
            answer(u, -EBADF, 0, 0);
            return;
        }
        err = f->failed;
        if (!err)
            err = load(f);
        uint64_t end = in->offset + in->size;
        if (!err)
            err = room(f, end);
        if (err) {
            f->failed = err;
            answer(u, err, 0, 0);
            return;
        }
        if (in->offset > f->size)
            memset(f->data + f->size, 0, in->offset - f->size);
        memcpy(f->data + in->offset, arg + sizeof(*in), in->size);
        if (end > f->size)
            f->size = (uint32_t)end;
        f->dirty = 1;
        struct fuse_write_out o = { .size = in->size };
        answer(u, 0, &o, sizeof(o));
        return;
    }
    case FUSE_FLUSH: {
        struct open_file *f = file_of(((const struct fuse_flush_in *)arg)->fh);
        answer(u, f ? save(f) : 0, 0, 0);
        return;
    }
    case FUSE_FSYNC: {
        struct open_file *f = file_of(((const struct fuse_fsync_in *)arg)->fh);
        answer(u, f ? save(f) : 0, 0, 0);
        return;
    }
    case FUSE_RELEASE: {
        struct open_file *f = file_of(((const struct fuse_release_in *)arg)->fh);
        if (f)
            close_file(f);
        answer(u, 0, 0, 0);
        return;
    }
    case FUSE_MKNOD:
    case FUSE_MKDIR: {
        int folder = h->opcode == FUSE_MKDIR;
        const char *name = (const char *)(arg + (folder ? sizeof(struct fuse_mkdir_in) : sizeof(struct fuse_mknod_in)));
        struct fuse_entry_out o;
        err = strlen(name) >= DRIVE_NAME_MAX ? -ENAMETOOLONG : path_of(node, name, path);
        if (!err) {
            err = ask(folder ? DRIVE_MKDIR : DRIVE_CREATE, path, 0, 0, 0, 0, 0, 0);
            if (err > 0)
                err = 0;
        }
        if (!err)
            err = make_entry(node, name, &o);
        answer(u, err, &o, sizeof(o));
        return;
    }
    case FUSE_UNLINK:
    case FUSE_RMDIR: {
        const char *name = (const char *)arg;
        err = path_of(node, name, path);
        if (!err)
            err = ask(h->opcode == FUSE_RMDIR ? DRIVE_RMDIR : DRIVE_UNLINK, path, 0, 0, 0, 0, 0, 0);
        if (err > 0)
            err = 0;
        if (!err) {
            uint64_t id = find_node(node, name);
            if (id)
                nodes[id - 1].gone = 1;
        }
        answer(u, err, 0, 0);
        return;
    }
    case FUSE_RENAME: {
        const struct fuse_rename_in *in = (const void *)arg;
        const char *from = (const char *)(arg + sizeof(*in));
        do_rename(u, node, in->newdir, from, from + strlen(from) + 1);
        return;
    }
    case FUSE_STATFS: {
        struct fuse_statfs_out o;
        memset(&o, 0, sizeof(o));
        void *got = 0;
        uint32_t len = 0;
        if (ask(DRIVE_STATFS, "/", 0, 0, 0, 0, &got, &len) >= 0 && len == sizeof(struct drive_space)) {
            struct drive_space s;
            memcpy(&s, got, sizeof(s));
            o.st.blocks = s.total / 4096;
            o.st.bfree = o.st.bavail = s.free / 4096;
        }
        free(got);
        o.st.bsize = o.st.frsize = 4096;
        o.st.namelen = DRIVE_NAME_MAX - 1;
        answer(u, 0, &o, sizeof(o));
        return;
    }
    case FUSE_ACCESS:
        answer(u, 0, 0, 0);
        return;
    case FUSE_DESTROY:
        answer(u, 0, 0, 0);
        return;
    default:
        answer(u, -ENOSYS, 0, 0);
        return;
    }
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: lkx-drivefs SOCKET FOLDER\n");
        return 2;
    }
    sock_path = argv[1];
    signal(SIGPIPE, SIG_IGN);
    nnodes = 256;
    nodes = calloc(nnodes, sizeof(*nodes));
    if (!nodes)
        return 1;
    nodes[0].used = 1;                  /* the root: FUSE_ROOT_ID */
    fuse_fd = open("/dev/fuse", O_RDWR | O_CLOEXEC);
    if (fuse_fd < 0) {
        perror("lkx-drivefs: /dev/fuse");
        return 1;
    }
    char options[128];
    snprintf(options, sizeof(options), "fd=%d,rootmode=40000,user_id=%u,group_id=%u", fuse_fd,
             (unsigned)getuid(), (unsigned)getgid());
    if (mount("lkx-drive", argv[2], "fuse.lkx-drive", MS_NOSUID | MS_NODEV | MS_NOEXEC, options)) {
        perror("lkx-drivefs: mount");
        return 1;
    }
    static uint8_t buf[REQ_BUF + 1] __attribute__((aligned(8)));
    for (;;) {
        ssize_t n = read(fuse_fd, buf, REQ_BUF);
        if (n < 0 && (errno == EINTR || errno == EAGAIN || errno == ENOENT))
            continue;
        if (n < (ssize_t)sizeof(struct fuse_in_header))
            break;                      /* unmounted */
        buf[n] = 0;                     /* names end in one anyway */
        handle((const struct fuse_in_header *)buf, buf + sizeof(struct fuse_in_header));
    }
    return 0;
}

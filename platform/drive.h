/* LiteKern Go: the phone's drive for a PC on the USB cable.
 *
 * The drive (the FAT32 one with Documents and Pictures) is lkx-shell's: it is
 * the only thing that reads or writes it, with its own FAT32 code. So that a PC
 * can use it too, the shell answers requests on a socket (platform/drive.c),
 * and lkx-drivefs (phone/tools/lkx-drivefs.c) turns that into a Linux folder
 * (FUSE), which the USB file transfer (umtprd) shows to the PC. There is still
 * only one writer.
 *
 * What the PC can't see: the system's folder, /LiteKern (settings, Wi-Fi
 * passwords, the PIN's hash), and whatever whoever's logged in may not see.
 * With a PIN or password, nothing at all while the phone is locked.
 *
 * A request: struct drive_request, the path, the second path (rename), then the
 * file's bytes (write). A reply: struct drive_reply, then `len` bytes. */
#ifndef LKX_DRIVE_H
#define LKX_DRIVE_H

#include <stdint.h>

#define DRIVE_SOCKET    "/run/lkx-drive.sock"
#define DRIVE_MAGIC     0x564b524cu         /* "LRKV" */
#define DRIVE_NAME_MAX  64                  /* kernel/fat32.h's FAT_NAME_MAX */
#define DRIVE_PATH_MAX  1024
#define DRIVE_FILE_MAX  (64u * 1024 * 1024) /* the biggest file that can be written */
#define DRIVE_LIST_MAX  4096                /* entries in one folder */

enum drive_op {
    DRIVE_STAT = 1,     /* path -> one struct drive_entry */
    DRIVE_LIST,         /* path -> struct drive_entry[]; ret: how many */
    DRIVE_READ,         /* path, offset, length -> bytes; ret: how many */
    DRIVE_WRITE,        /* path, data: the file's whole new contents (made if it isn't there) */
    DRIVE_CREATE,       /* path: an empty file */
    DRIVE_MKDIR,        /* path */
    DRIVE_UNLINK,       /* path: a file */
    DRIVE_RMDIR,        /* path: an empty folder */
    DRIVE_RENAME,       /* path -> path2, in the same folder (else -EXDEV) */
    DRIVE_STATFS,       /* -> struct drive_space */
};

struct drive_request {
    uint32_t magic, op;
    uint32_t offset, length;        /* READ: where and how much; WRITE: the data's length */
    uint16_t path_len, path2_len;   /* without a NUL */
};

struct drive_reply {
    int32_t ret;                    /* 0 or more, or a negative errno (Linux's numbers) */
    uint32_t len;                   /* the bytes that follow */
};

struct drive_entry {
    char name[DRIVE_NAME_MAX];
    uint32_t size;
    uint16_t date, time;            /* FAT's */
    uint8_t is_dir, pad[3];
};

struct drive_space {
    uint64_t total, free;           /* bytes */
};

#ifndef LKX_DRIVE_CLIENT            /* the shell's side */
#include <poll.h>
/* Listen, on $LKX_DRIVE_SOCKET, or on the phone (LKX_TARGET) on DRIVE_SOCKET. */
void drive_init(void);
/* Answer what has come; how many requests. */
int drive_schedule(void);
/* The sockets to wake up for. */
int drive_fds(struct pollfd *out, int max);
#endif

#endif

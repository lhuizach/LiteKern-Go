/* LiteKern Go: the reset for handing the phone to someone new (tools/handover-reset.sh starts it).
 *
 * If /extras/lkx-reset is there when the shell starts, before anything is loaded:
 *   - the data disk is emptied: settings, the account and its PIN, saved Wi-Fi, family controls (rules, the
 *     parents' links, the screen time), photos, documents, game scores, R3lay's login (settings_erase_all);
 *   - from the extras area: the songs (music/), files waiting for LiteSuite (inbox/), the weather city, the film
 *     before this one, and the browser's sandbox home except its settings and graphics caches (the cookies and
 *     web storage, so every site's login, and leftovers from development);
 *   - then the first-run setup is asked for (/extras/lkx-setup), as on a phone that was just flashed.
 * Kept: the system, the browser engine and the 3D helper, the welcome film, LiteConnekt's pairing with the
 * owner's PC (/extras/lkx-connekt), and ssh with the owner's key (that's in the system image).
 * On the PC: LKX_EXTRAS_ROOT=DIR stands in for /extras (the tests). */
#define _XOPEN_SOURCE 700
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "kernel/printk.h"
#include "kernel/settings.h"
#include "platform/platform.h"

static int removed;

static int rm_one(const char *path, const struct stat *st, int kind, struct FTW *ftw)
{
    (void)st;
    if (ftw->level == 0)                    /* the folder itself stays */
        return 0;
    if ((kind == FTW_DP ? rmdir(path) : unlink(path)) == 0)
        removed++;
    else
        kprintf("handover: couldn't delete %s (%s)\n", path, strerror(errno));
    return 0;
}

/* What's inside `dir` (the folder stays), or `dir` itself if it's a file. */
static void wipe(const char *root, const char *rel)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", root, rel);
    struct stat st;
    if (lstat(path, &st))
        return;
    if (!S_ISDIR(st.st_mode)) {
        if (unlink(path) == 0)
            removed++;
        return;
    }
    nftw(path, rm_one, 16, FTW_DEPTH | FTW_PHYS);
}

/* The browser's home in the sandbox: everything but its settings and the graphics caches (slow to rebuild). */
static void wipe_sandbox_home(const char *root)
{
    static const char *const keep[] = { ".", "..", ".config", ".cache", 0 };
    char home[512];
    snprintf(home, sizeof(home), "%s/alpine/root", root);
    DIR *d = opendir(home);
    if (!d)
        return;
    struct dirent *e;
    while ((e = readdir(d))) {
        int k = 0;
        while (keep[k] && strcmp(keep[k], e->d_name))
            k++;
        if (keep[k])
            continue;
        char rel[300];
        snprintf(rel, sizeof(rel), "alpine/root/%s", e->d_name);
        wipe(root, rel);
        char full[600];
        snprintf(full, sizeof(full), "%s/%s", root, rel);
        if (rmdir(full) == 0)
            removed++;
    }
    closedir(d);
    wipe(root, "alpine/root/.cache/wpe");   /* the browser's page cache */
}

void handover_reset(void)
{
    const char *root = getenv("LKX_EXTRAS_ROOT");
    char flag[512], setup[512];
    if (!root)
        root = "/extras";
    snprintf(flag, sizeof(flag), "%s/lkx-reset", root);
    snprintf(setup, sizeof(setup), "%s/lkx-setup", root);
    if (access(flag, F_OK))
        return;
    kprintf("handover: resetting the phone for someone new\n");
    int disk = settings_erase_all();
    if (disk < 0) {
        kprintf("handover: the data disk couldn't be emptied (%d): nothing else is touched, the reset stays asked for\n", disk);
        return;
    }
    kprintf("handover: the data disk is empty (%d things deleted at its top)\n", disk);
    removed = 0;
    wipe(root, "music");
    wipe(root, "inbox");
    wipe(root, "weather.cfg");
    wipe(root, "lkx-film.avi.prev");
    wipe_sandbox_home(root);
    kprintf("handover: %d things deleted from the extras area\n", removed);
    int fd = open(setup, O_WRONLY | O_CREAT, 0600);
    if (fd >= 0)
        close(fd);
    unlink(flag);
    sync();
    kprintf("handover: done; the first-run setup comes next\n");
}

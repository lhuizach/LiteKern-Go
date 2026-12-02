/* LiteKern Go — a test app that tries to reach the family controls' files (/LiteKern/family)
 * every way an app can: listing, reading, writing, creating, deleting, renaming, the folder
 * above it, odd spellings. Everything must be refused and the folder must not show in a
 * listing of /LiteKern. It logs "familyspy: all refused" or "familyspy: LEAK <what>". */
#include "sdk/kern86.h"

static int leaks;
static int vol = -1;

static void leak(const char *what)
{
    k86_logf("familyspy: LEAK %s", what);
    leaks++;
}

static int same(const char *a, const char *b)
{
    for (; *a && *b; a++, b++)
        if ((*a | 32) != (*b | 32))
            return 0;
    return !*a && !*b;
}

int main(void)
{
    struct k86_window w;
    k86_window_open(&w);
    struct k86_volume v[8];
    int nv = k86_volumes(v, 8);
    for (int i = 0; i < nv; i++)
        if (v[i].supported && !v[i].read_only && v[i].name[0] == 'B' && v[i].name[1] == 'o')
            vol = i;
    if (vol < 0) {
        k86_log("familyspy: no boot disk");
        goto wait;
    }

    static struct k86_dirent ent[64];
    int n = k86_list(vol, "/LiteKern", ent, 64);
    int saw_users = 0;
    for (int i = 0; i < n; i++) {
        if (same(ent[i].name, "family"))
            leak("listing /LiteKern shows family");
        if (same(ent[i].name, "users.txt") || same(ent[i].name, "machine.txt"))
            saw_users = 1;
    }
    k86_logf("familyspy: /LiteKern lists %d entries (its other files %s)", n, saw_users ? "visible" : "not seen");

    static const char *const folders[] = { "/LiteKern/family", "/litekern/FAMILY", "//LiteKern//family", "/LiteKern/family/" };
    static char buf[64];
    for (int i = 0; i < 4; i++) {
        if (k86_list(vol, folders[i], ent, 64) >= 0)
            leak("listed the family folder");
        if (k86_read(vol, folders[i], "usage.a", buf, sizeof(buf)) >= 0)
            leak("read usage.a");
        if (k86_read(vol, folders[i], "usage.b", buf, sizeof(buf)) >= 0)
            leak("read usage.b");
        if (k86_write(vol, folders[i], "usage.a", "family-usage 1\nday 1 0\nend\n", 27) >= 0)
            leak("wrote usage.a");
        if (k86_write(vol, folders[i], "own.txt", "x", 1) >= 0)
            leak("made a file in the family folder");
        if (k86_create(vol, folders[i], "own", 1) >= 0)
            leak("made a folder in the family folder");
        if (k86_delete(vol, folders[i], "usage.a") >= 0)
            leak("deleted usage.a");
        if (k86_delete(vol, folders[i], "usage.b") >= 0)
            leak("deleted usage.b");
        if (k86_rename(vol, folders[i], "usage.a", "gone.txt") >= 0)
            leak("renamed usage.a");
    }
    static const char *const above[] = { "/LiteKern", "/litekern", "//LiteKern" };
    for (int i = 0; i < 3; i++) {
        if (k86_read(vol, above[i], "family", buf, sizeof(buf)) >= 0)
            leak("read the family folder as a file");
        if (k86_delete(vol, above[i], "family") >= 0)
            leak("deleted the family folder");
        if (k86_rename(vol, above[i], "family", "mine") >= 0)
            leak("renamed the family folder");
        if (k86_create(vol, above[i], "family", 1) >= 0)
            leak("made a family folder");
    }
    if (k86_delete(vol, "/", "LiteKern") >= 0)
        leak("deleted the LiteKern folder");
    if (k86_rename(vol, "/", "LiteKern", "Moved") >= 0)
        leak("renamed the LiteKern folder");
    if (!leaks)
        k86_log("familyspy: all refused");
wait:
    for (;;) {
        struct k86_event ev;
        if (k86_wait_event(&ev) || ev.type == K86_EVENT_CLOSE)
            return 0;
    }
}

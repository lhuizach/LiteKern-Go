/* Icon packs: see kernel/iconpack.h. The file (.lkxi):
 *   "LKXI" u32 version (1) u32 count u32 size (112)
 *   count x { char name[24]; u32 offset; u32 packed_len }   offset from the file's start
 *   the icons: each size*size*4 bytes of 0xAARRGGBB (little-endian u32), raw deflate. */
#include "kernel/iconpack.h"
#include "kernel/inflate.h"
#include "kernel/pmm.h"
#include "kernel/printk.h"
#include "kernel/string.h"
#include "kernel/errno.h"
#include "kernel/gfx.h"

#define PACK_ICONS 48
#define FILE_MAX (2u << 20)

static const char *const names[ICONPACKS] = { "default", "aero", "garage", "minimal", "arcade" };
static const char *const titles[ICONPACKS] = { "Default", "Aero", "Garage", "Minimal", "Arcade" };

struct entry {
    char name[24];
    uint32_t offset, len;
};

static int cur;                                 /* the chosen pack */
static struct icon pack[PACK_ICONS];
static char pack_names[PACK_ICONS][24];
static int npack;
static uint32_t *pack_px;                       /* all its icons, one after another */
static uint32_t pack_px_cap;                    /* in pixels */
static uint8_t *file_buf;                       /* the last file read */
static int file_of = -1;                        /* ... which pack it is */
static uint32_t file_len;

const char *iconpack_name(int i) { return i >= 0 && i < ICONPACKS ? names[i] : 0; }
const char *iconpack_title(int i) { return i >= 0 && i < ICONPACKS ? titles[i] : 0; }
int iconpack_current(void) { return cur; }

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* Pack i's file into file_buf, checked. 0 or an error. */
static int read_pack(int i)
{
    if (i == file_of)
        return 0;
    if (!plat_asset_read)
        return -ENOSYS;
    if (!file_buf) {
        file_buf = (uint8_t *)pmm_alloc_contiguous(FILE_MAX / PAGE_SIZE);
        if (!file_buf)
            return -ENOMEM;
    }
    char rel[64];
    ksnprintf(rel, sizeof(rel), "icon-packs/%s.lkxi", names[i]);
    file_of = -1;
    int n = plat_asset_read(rel, file_buf, FILE_MAX);
    if (n < 16)
        return n < 0 ? n : -EINVAL;
    uint32_t count = rd32(file_buf + 8), size = rd32(file_buf + 12);
    if (memcmp(file_buf, "LKXI", 4) || rd32(file_buf + 4) != 1 || size != 112 || !count || count > PACK_ICONS ||
        16 + count * sizeof(struct entry) > (uint32_t)n)
        return -EINVAL;
    for (uint32_t k = 0; k < count; k++) {
        const uint8_t *e = file_buf + 16 + k * sizeof(struct entry);
        uint32_t off = rd32(e + 24), len = rd32(e + 28);
        if (off > (uint32_t)n || len > (uint32_t)n - off)
            return -EINVAL;
    }
    file_of = i;
    file_len = (uint32_t)n;
    return 0;
}

/* Icon k of the file in file_buf inflated into out (112*112 pixels). 0 or an error. */
static int unpack_icon(uint32_t k, uint32_t *out, char *name)
{
    const uint8_t *e = file_buf + 16 + k * sizeof(struct entry);
    uint32_t off = rd32(e + 24), len = rd32(e + 28);
    if (name) {
        memcpy(name, e, 23);
        name[23] = '\0';
    }
    int got = inflate_raw(file_buf + off, len, (uint8_t *)out, 112 * 112 * 4);
    return got == 112 * 112 * 4 ? 0 : -EINVAL;
}

int iconpack_available(int i)
{
    if (i == 0)
        return 1;
    if (i < 0 || i >= ICONPACKS)
        return 0;
    return read_pack(i) == 0;
}

int iconpack_set(int i)
{
    if (i < 0 || i >= ICONPACKS)
        return -EINVAL;
    if (i == 0) {
        cur = 0;
        npack = 0;
        kprintf("iconpack: Default\n");
        return 0;
    }
    int err = read_pack(i);
    if (err) {
        kprintf("iconpack: %s can't be read (%d)\n", names[i], err);
        return err;
    }
    uint32_t count = rd32(file_buf + 8);
    if (pack_px_cap < count * 112 * 112) {
        uint32_t px = PACK_ICONS * 112 * 112;
        pack_px = (uint32_t *)pmm_alloc_contiguous((px * 4 + PAGE_SIZE - 1) / PAGE_SIZE);
        if (!pack_px)
            return -ENOMEM;
        pack_px_cap = px;
    }
    int n = 0;
    for (uint32_t k = 0; k < count; k++) {
        uint32_t *out = pack_px + (uint32_t)n * 112 * 112;
        if (unpack_icon(k, out, pack_names[n]))
            continue;                           /* a broken icon: the default one stays */
        pack[n] = (struct icon){ pack_names[n], 112, 112, out };
        n++;
    }
    npack = n;
    cur = i;
    kprintf("iconpack: %s, %d icons\n", names[i], n);
    return 0;
}

int iconpack_set_name(const char *name)
{
    for (int i = 0; i < ICONPACKS; i++)
        if (!strcmp(names[i], name))
            return iconpack_set(i);
    return -ENOENT;
}

const struct icon *iconpack_find(const char *name)
{
    if (!cur)
        return 0;
    for (int k = 0; k < npack; k++)
        if (!strcmp(pack[k].name, name))
            return &pack[k];
    return 0;
}

/* --- previews for the chooser ------------------------------------------------------------- */
#define PREVIEWS 24
static struct {
    int pack, w;
    char name[24];
    uint32_t *px;
} pv[PREVIEWS];
static uint32_t *pv_tmp;

const uint32_t *iconpack_preview(int i, const char *name, int w)
{
    if (i < 0 || i >= ICONPACKS || w < 8 || w > 112)
        return 0;
    for (int k = 0; k < PREVIEWS; k++)
        if (pv[k].px && pv[k].pack == i && pv[k].w == w && !strcmp(pv[k].name, name))
            return pv[k].px;
    int slot = -1;
    for (int k = 0; k < PREVIEWS && slot < 0; k++)
        if (!pv[k].px)
            slot = k;
    if (slot < 0)
        return 0;
    const uint32_t *src = 0;
    if (i == 0) {
        for (int k = 0; k < icon_count; k++)
            if (!strcmp(icons[k].name, name) && icons[k].w == 112)
                src = icons[k].px;
    } else {
        if (!pv_tmp)
            pv_tmp = (uint32_t *)pmm_alloc_contiguous((112 * 112 * 4 + PAGE_SIZE - 1) / PAGE_SIZE);
        if (!pv_tmp || read_pack(i))
            return 0;
        uint32_t count = rd32(file_buf + 8);
        for (uint32_t k = 0; k < count && !src; k++) {
            const uint8_t *e = file_buf + 16 + k * sizeof(struct entry);
            char en[24];
            memcpy(en, e, 23);
            en[23] = 0;
            if (!strcmp(en, name) && !unpack_icon(k, pv_tmp, 0))
                src = pv_tmp;
        }
    }
    if (!src)
        return 0;
    uint32_t *out = (uint32_t *)pmm_alloc_contiguous(((uint32_t)(w * w * 4) + PAGE_SIZE - 1) / PAGE_SIZE);
    if (!out)
        return 0;
    gfx_scale_argb(src, 112, 112, 112, out, w, w);
    pv[slot].pack = i;
    pv[slot].w = w;
    memcpy(pv[slot].name, name, strlen(name) < 23 ? strlen(name) + 1 : 24);
    pv[slot].name[23] = '\0';
    pv[slot].px = out;
    return out;
}

/* --- a pack's matching wallpaper --------------------------------------------------------------- */
#define WALL_MAX (1u << 20)
static uint8_t *wall_buf;
static int wall_of = -1, wall_len, wall_seen[ICONPACKS];   /* wall_seen: 0 not looked, 1 there, -1 not */

int iconpack_wallpaper(int i, const void **data, uint32_t *size)
{
    if (i <= 0 || i >= ICONPACKS || !plat_asset_read)
        return -ENOENT;
    if (wall_of != i) {
        if (!wall_buf)
            wall_buf = (uint8_t *)pmm_alloc_contiguous(WALL_MAX / PAGE_SIZE);
        if (!wall_buf)
            return -ENOMEM;
        char rel[64];
        ksnprintf(rel, sizeof(rel), "icon-packs/%s.lkxw", names[i]);
        wall_of = -1;
        int n = plat_asset_read(rel, wall_buf, WALL_MAX);
        wall_seen[i] = n > 16 ? 1 : -1;
        if (n <= 16)
            return n < 0 ? n : -EINVAL;
        wall_of = i;
        wall_len = n;
    }
    *data = wall_buf;
    *size = (uint32_t)wall_len;
    return 0;
}

int iconpack_has_wallpaper(int i)
{
    if (i <= 0 || i >= ICONPACKS)
        return 0;
    if (!wall_seen[i]) {
        const void *d;
        uint32_t n;
        iconpack_wallpaper(i, &d, &n);
    }
    return wall_seen[i] > 0;
}

void iconpack_previews_flush(void)
{
    for (int k = 0; k < PREVIEWS; k++) {
        if (!pv[k].px)
            continue;
        uint32_t bytes = (uint32_t)(pv[k].w * pv[k].w * 4);
        for (uint32_t off = 0; off < bytes; off += PAGE_SIZE)
            pmm_free((uintptr_t)pv[k].px + off);
        pv[k].px = 0;
    }
}

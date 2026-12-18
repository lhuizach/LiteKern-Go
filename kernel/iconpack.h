/* LiteKern Go — icon packs (docs/ICON-PACKS-PLAN.md). A pack redraws the apps' icons; Default is the built-in set
 * (kernel/icon.h). Each other pack is one file, <LKX_APPS>/icon-packs/<name>.lkxi in the system image (made by
 * tools/iconpack-pack.py from assets/icon-packs/<name>/), read through the platform when it's chosen. Only the
 * chosen pack is in memory (about 1.2 MB); icon_find gives its icon where it has one, else the default. */
#ifndef LKX_ICONPACK_H
#define LKX_ICONPACK_H

#include "kernel/icon.h"

#define ICONPACKS 5                     /* Default, then the packs, in the order they're offered */
const char *iconpack_name(int i);       /* "default", "aero", ... (NULL past the end) */
const char *iconpack_title(int i);      /* "Default", "Aero", ... */
int iconpack_current(void);             /* its index */
int iconpack_available(int i);          /* its file is there (Default always) */
/* Choose pack i (0: Default). 0, or an error and nothing changes. Callers flush their icon caches after. */
int iconpack_set(int i);
int iconpack_set_name(const char *name);
/* The chosen pack's icon of that name, or NULL (then the default one). */
const struct icon *iconpack_find(const char *name);
/* A picture of pack i's icon `name`, shrunk to w x w, for a chooser; kept until iconpack_previews_flush. NULL if
 * the pack or the icon isn't there. */
const uint32_t *iconpack_preview(int i, const char *name, int w);
void iconpack_previews_flush(void);
/* Pack i's matching wallpaper (<LKX_APPS>/icon-packs/<name>.lkxw): 1 if it's there. */
int iconpack_has_wallpaper(int i);
/* ... read into *data (kept until the next call), its size; 0 or an error. */
int iconpack_wallpaper(int i, const void **data, uint32_t *size);

/* The platform's: reads <LKX_APPS>/<rel> into buf (at most max bytes); the size read, or a negative error.
 * Weak: a system without it has only Default. */
int plat_asset_read(const char *rel, void *buf, uint32_t max) __attribute__((weak));

#endif

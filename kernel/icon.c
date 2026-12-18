#include "kernel/icon.h"
#include "kernel/iconpack.h"

static int same(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

const struct icon *icon_find(const char *name)
{
    const struct icon *p = iconpack_find(name);     /* the chosen icon pack's, where it has one */
    if (p)
        return p;
    for (int i = 0; i < icon_count; i++)
        if (same(icons[i].name, name))
            return &icons[i];
    return 0;
}

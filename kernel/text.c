#include "kernel/text.h"

const struct text_glyph *text_glyph_of(const struct text_face *f, char c)
{
    unsigned char u = (unsigned char)c;
    if (u >= 0x80 + TEXT_EXTRA && u < 0x80 + TEXT_EXTRA + TEXT_MORE && f->more)
        return &f->glyphs[95 + TEXT_EXTRA + 96 + (u - 0x80 - TEXT_EXTRA)];
    if (u >= 0xa0)
        return &f->glyphs[95 + TEXT_EXTRA + (u - 0xa0)];
    if (u >= 0x80 && u < 0x80 + TEXT_EXTRA)
        return &f->glyphs[95 + (u - 0x80)];
    return &f->glyphs[(u >= 32 && u <= 126 ? u : '?') - 32];
}

/* The bytes 0x80 .. 0x8e, in order (0x8f is TEXT_MISSING). */
static const uint16_t symbol_cp[TEXT_EXTRA + TEXT_MORE - 1] = {
    0x2212, 0x00d7, 0x00f7, 0x2026,
    0x0153, 0x0152, 0x0178, 0x20ac, 0x2019, 0x2018, 0x201c, 0x201d, 0x2013, 0x2014, 0x2022,
};

int text_byte(uint32_t cp)
{
    if ((cp >= 32 && cp < 127) || (cp >= 0xa0 && cp <= 0xff))
        return (int)cp;
    for (int i = 0; i < TEXT_EXTRA + TEXT_MORE - 1; i++)
        if (symbol_cp[i] == cp)
            return 0x80 + i;
    return -1;
}

uint32_t text_codepoint(uint8_t byte)
{
    if (byte < 0x80 || byte >= 0xa0)
        return byte;
    return byte - 0x80 < TEXT_EXTRA + TEXT_MORE - 1 ? symbol_cp[byte - 0x80] : 0xfffd;
}

int text_utf8_next(const char *s, int len, uint32_t *cp)
{
    const unsigned char *p = (const unsigned char *)s;
    unsigned c = p[0];
    int n = c < 0x80 ? 1 : c >= 0xc2 && c < 0xe0 ? 2 : c >= 0xe0 && c < 0xf0 ? 3 : c >= 0xf0 && c < 0xf5 ? 4 : 0;
    if (n == 1) {
        *cp = c;
        return 1;
    }
    if (n && n <= len) {
        uint32_t v = c & (0x7fu >> n);
        int i = 1;
        while (i < n && (p[i] & 0xc0) == 0x80)
            v = v << 6 | (p[i++] & 0x3fu);
        /* whole, not written the long way round, not half a surrogate pair, in range */
        if (i == n && !(n == 3 && (v < 0x800 || (v >= 0xd800 && v < 0xe000))) &&
            !(n == 4 && (v < 0x10000 || v > 0x10ffff))) {
            *cp = v;
            return n;
        }
    }
    *cp = 0xfffd;
    return 1;
}

int text_utf8_put(uint32_t cp, char *out)
{
    if (cp < 0x80) {
        out[0] = (char)cp;
        return 1;
    }
    int n = cp < 0x800 ? 2 : cp < 0x10000 ? 3 : 4;
    for (int i = n - 1; i; i--) {
        out[i] = (char)(0x80 | (cp & 63));
        cp >>= 6;
    }
    out[0] = (char)((0xf00u >> n) | cp);
    return n;
}

/* (a * alpha + b * (255 - alpha)) / 255, per channel, rounded. */
static uint32_t blend(uint32_t a, uint32_t b, uint32_t alpha)
{
    uint32_t rb = (a & 0xff00ff) * alpha + (b & 0xff00ff) * (255 - alpha) + 0x800080;
    uint32_t g = (a & 0x00ff00) * alpha + (b & 0x00ff00) * (255 - alpha) + 0x008000;
    rb = (rb + ((rb >> 8) & 0xff00ff)) >> 8 & 0xff00ff;
    g = (g + ((g >> 8) & 0x00ff00)) >> 8 & 0x00ff00;
    return rb | g;
}

static void draw_glyph(struct gfx_surface *s, int x, int y, const struct text_face *f,
                       const struct text_glyph *g, uint32_t colour)
{
    const uint8_t *cov = f->cov + g->off;
    for (int row = 0; row < g->h; row++) {
        int py = y + g->yoff + row;
        if (py < 0 || py >= s->h)
            continue;
        uint32_t *line = s->px + py * s->stride;
        for (int col = 0; col < g->w; col++) {
            int px = x + g->xoff + col;
            uint32_t a = cov[row * g->w + col];
            if (!a || px < 0 || px >= s->w)
                continue;
            line[px] = a == 255 ? colour : blend(colour, line[px], a);
        }
    }
}

int text_draw_face(struct gfx_surface *s, int x, int y, const char *str, const struct text_face *f,
                   uint32_t colour)
{
    int pen64 = x * 64;
    for (int i = 0; str[i]; i++) {
        const struct text_glyph *g = text_glyph_of(f, str[i]);
        if (g->w)
            draw_glyph(s, (pen64 + 32) >> 6, y, f, g, colour);
        pen64 += g->adv64;
    }
    return ((pen64 + 32) >> 6) - x;
}

int text_width_face(const char *str, const struct text_face *f)
{
    int pen64 = 0;
    for (int i = 0; str[i]; i++)
        pen64 += text_glyph_of(f, str[i])->adv64;
    return (pen64 + 32) >> 6;
}

int text_draw_n(struct gfx_surface *s, int x, int y, const char *str, int n, enum text_style st,
                uint32_t colour)
{
    const struct text_face *f = &text_faces[st];
    int pen64 = x * 64;
    for (int i = 0; i < n && str[i]; i++) {
        const struct text_glyph *g = text_glyph_of(f, str[i]);
        if (g->w)
            draw_glyph(s, (pen64 + 32) >> 6, y, f, g, colour);
        pen64 += g->adv64;
    }
    return ((pen64 + 32) >> 6) - x;
}

int text_draw(struct gfx_surface *s, int x, int y, const char *str, enum text_style st,
              uint32_t colour)
{
    return text_draw_n(s, x, y, str, 0x7fffffff, st, colour);
}

int text_width_n(const char *str, int n, enum text_style st)
{
    const struct text_face *f = &text_faces[st];
    int w64 = 0;
    for (int i = 0; i < n && str[i]; i++)
        w64 += text_glyph_of(f, str[i])->adv64;
    return (w64 + 32) >> 6;
}

int text_width(const char *str, enum text_style st)
{
    return text_width_n(str, 0x7fffffff, st);
}

int text_advance64(char c, enum text_style st)
{
    return text_glyph_of(&text_faces[st], c)->adv64;
}

int text_height(enum text_style st)
{
    return text_faces[st].ascent + text_faces[st].descent;
}

int text_index_at(const char *str, enum text_style st, int x)
{
    const struct text_face *f = &text_faces[st];
    int pen64 = 0, i = 0;
    for (; str[i]; i++) {
        int adv = text_glyph_of(f, str[i])->adv64;
        if (x * 64 < pen64 + adv / 2)
            return i;
        pen64 += adv;
    }
    return i;
}

int text_draw_fit(struct gfx_surface *s, int x, int y, const char *str, int max_w,
                  enum text_style st, uint32_t colour)
{
    if (text_width(str, st) <= max_w)
        return text_draw(s, x, y, str, st, colour);
    int dots = text_width(TEXT_ELLIPSIS, st), n = 0;
    while (str[n] && text_width_n(str, n + 1, st) + dots <= max_w)
        n++;
    while (n > 0 && str[n - 1] == ' ')
        n--;                            /* "Holiday ..." reads worse than "Holiday..." */
    int w = text_draw_n(s, x, y, str, n, st, colour);
    return w + text_draw(s, x + w, y, TEXT_ELLIPSIS, st, colour);
}

/* LiteKern X — the GUI's text: a proportional, anti-aliased font (Phase 3
 * §5), Ubuntu Sans rasterised at build time (assets/fonts/, tools/font2c.py).
 * The console keeps the 8x16 bitmap font (kernel/font.h).
 *
 * Each style is one size and weight. Text is drawn with its line box's top
 * at y: the box is text_height() tall, and the glyphs are blended into the
 * surface by their coverage (straight alpha over whatever is there). Printable
 * ASCII, a few symbols and the French letters Latin-1 lacks as the bytes below, and
 * Latin-1 (0xA0-0xFF) as its own bytes, for accents; other bytes draw as '?'. Text
 * here isn't UTF-8: text_byte() and text_utf8_next() convert. */
#ifndef LKX_TEXT_H
#define LKX_TEXT_H

#include <stdint.h>
#include "kernel/gfx.h"

#define TEXT_MINUS    "\x80"     /* U+2212 */
#define TEXT_TIMES    "\x81"     /* U+00D7 */
#define TEXT_DIVIDE   "\x82"     /* U+00F7 */
#define TEXT_ELLIPSIS "\x83"     /* U+2026 */
#define TEXT_EXTRA    4
/* What French and word processors need beyond Latin-1. In a font's glyph table these
 * come after Latin-1, and only the GUI's own faces have them (not the clocks'). */
#define TEXT_OE       "\x84"     /* U+0153 */
#define TEXT_OE_CAP   "\x85"     /* U+0152 */
#define TEXT_Y_CAP    "\x86"     /* U+0178 */
#define TEXT_EURO     "\x87"     /* U+20AC */
#define TEXT_RSQUO    "\x88"     /* U+2019, the apostrophe word processors write */
#define TEXT_LSQUO    "\x89"     /* U+2018 */
#define TEXT_LDQUO    "\x8a"     /* U+201C */
#define TEXT_RDQUO    "\x8b"     /* U+201D */
#define TEXT_EN_DASH  "\x8c"     /* U+2013 */
#define TEXT_EM_DASH  "\x8d"     /* U+2014 */
#define TEXT_BULLET   "\x8e"     /* U+2022 */
#define TEXT_MISSING  "\x8f"     /* an empty box: a character the font can't show */
#define TEXT_MORE     12         /* 0x84 .. 0x8f */

/* A byte that is a character (for text typed on the keyboard). */
static inline int text_typable(uint8_t c)
{
    return (c >= 32 && c < 127) || (c >= 0x80 && c < 0x84 + TEXT_MORE - 1) || c >= 0xa0;
}

/* The byte that draws Unicode character cp, or -1 if the font has none. */
int text_byte(uint32_t cp);
/* The Unicode character a byte stands for (U+FFFD for a byte that is none). */
uint32_t text_codepoint(uint8_t byte);
/* One character of UTF-8: returns the bytes it took (at least 1) and sets *cp,
 * to U+FFFD with 1 taken if they aren't valid UTF-8. len must be above 0. */
int text_utf8_next(const char *s, int len, uint32_t *cp);
/* cp as UTF-8 into out (room for 4); returns the bytes written. */
int text_utf8_put(uint32_t cp, char *out);

enum text_style {
    TEXT_BODY,          /* 30 px regular: most text */
    TEXT_BOLD,          /* 30 px bold: buttons, titles */
    TEXT_SMALL,         /* 26 px regular: captions */
    TEXT_HEADING,       /* 40 px bold: dialog and page headings */
    TEXT_LARGE,         /* 64 px light: big numbers (Calculator) */
    TEXT_FACES
};

struct text_glyph {
    uint8_t w, h;
    int8_t xoff, yoff;  /* from the pen position and the line box's top */
    uint16_t adv64;     /* advance, 1/64 px */
    uint32_t off;       /* into the face's coverage */
};

struct text_face {
    const char *name;
    int size, ascent, descent;
    const struct text_glyph *glyphs;    /* for ' ' .. '~', then the TEXT_EXTRA symbols */
    const uint8_t *cov;
    int more;                           /* 1: the TEXT_MORE glyphs follow Latin-1 */
};

/* The glyph a face draws for a byte of text. */
const struct text_glyph *text_glyph_of(const struct text_face *f, char c);

/* Generated (build/gen/uifont.c). */
extern const struct text_face text_faces[TEXT_FACES];

/* Draw / measure with a face of its own, such as the lock screen's clock
 * (loaded from the ramdisk); its line box is face->ascent + face->descent tall. */
int text_draw_face(struct gfx_surface *s, int x, int y, const char *str, const struct text_face *f,
                   uint32_t colour);
int text_width_face(const char *str, const struct text_face *f);

/* Draw; returns the width drawn. */
int text_draw(struct gfx_surface *s, int x, int y, const char *str, enum text_style st,
              uint32_t colour);
/* The first n characters only. */
int text_draw_n(struct gfx_surface *s, int x, int y, const char *str, int n, enum text_style st,
                uint32_t colour);
/* Draw in at most max_w pixels, ending in an ellipsis if it doesn't fit. */
int text_draw_fit(struct gfx_surface *s, int x, int y, const char *str, int max_w,
                  enum text_style st, uint32_t colour);

int text_width(const char *str, enum text_style st);
int text_width_n(const char *str, int n, enum text_style st);
int text_height(enum text_style st);        /* the line box */
/* One character's width in 1/64 px, to lay text out without rounding at each step. */
int text_advance64(char c, enum text_style st);
/* The character boundary (0..strlen) nearest to x pixels into the text. */
int text_index_at(const char *str, enum text_style st, int x);

#endif

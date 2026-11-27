/* The text being worked on: a gap buffer of Unicode characters, where its
 * lines on the screen start (word wrapped; only the edited paragraph is
 * wrapped again), and undo. */
#ifndef LITESUITE_BUF_H
#define LITESUITE_BUF_H

#include <stddef.h>
#include <stdint.h>

#define BUF_UNDO_MAX 400

/* One change: at pos, `ndel` characters (del) became `nins` (ins). */
struct buf_change {
    size_t pos, ndel, nins;
    uint32_t *del, *ins;
    unsigned before, after;             /* which state of the text, either side of it */
};

struct buf {
    uint32_t *t;
    size_t cap, gap, gap_len;           /* the gap: t[gap .. gap + gap_len) */
    size_t len;

    uint32_t *line;                     /* where each screen line starts; line[0] is 0 */
    size_t nlines, cap_lines;
    int width;                          /* of a line, px */
    int (*advance)(uint32_t c);         /* a character's width, 1/64 px */

    struct buf_change undo[BUF_UNDO_MAX], redo[BUF_UNDO_MAX];
    int nundo, nredo;
    unsigned state, saved, states;      /* which state the text is in; which is on the disk */
};

/* Takes a copy of text. 0, or -1 (no memory). */
int buf_init(struct buf *b, const uint32_t *text, size_t n, int width, int (*advance)(uint32_t));
void buf_free(struct buf *b);

static inline uint32_t buf_at(const struct buf *b, size_t i)
{
    return b->t[i < b->gap ? i : i + b->gap_len];
}

/* The whole text, in one piece (valid until the next change). */
const uint32_t *buf_text(struct buf *b);

/* ndel characters at pos become the nins in ins. 0, or -1 (no memory: nothing changed). */
int buf_replace(struct buf *b, size_t pos, size_t ndel, const uint32_t *ins, size_t nins);
/* Undo, redo: where the cursor goes, or -1 if there's nothing to do. */
long buf_undo(struct buf *b);
long buf_redo(struct buf *b);
static inline int buf_dirty(const struct buf *b) { return b->state != b->saved; }
static inline void buf_saved(struct buf *b) { b->saved = b->state; }

/* Wrap everything again, for a new width. 0, or -1. */
int buf_rewrap(struct buf *b, int width);
/* The screen line pos is on. */
size_t buf_line_of(const struct buf *b, size_t pos);
/* The last place the cursor can be on a line (before its newline, or its last character). */
size_t buf_line_last(const struct buf *b, size_t line);
/* pos's distance from its line's start, px; and the position on a line nearest to x px. */
int buf_x_of(const struct buf *b, size_t pos);
size_t buf_pos_at(const struct buf *b, size_t line, int x);

#endif

/* Changing a Word document, a paragraph at a time. The rule
 * (docs/LITESUITE-PLAN.md): only what was changed is written differently.
 *
 * A changed paragraph is held as its XML, made again from its text and looks,
 * and read back by docx.c like any other. Saving puts those into the file's own
 * word/document.xml in place of the old ones; every other byte of it, and every
 * other part of the zip, is copied.
 *
 * A paragraph with something that couldn't be written back (a picture, a field,
 * tracked changes, a footnote...) can't be changed: dx_can_edit says no. */
#ifndef LITESUITE_DXEDIT_H
#define LITESUITE_DXEDIT_H

#include "docx.h"

#define DX_NO     (-1)          /* it can't be done here */
#define DX_MEMORY (-2)

/* A place: in the paragraph with this uid, before its character `off`. */
struct dx_pos {
    int uid, off;
};

/* What a change did to the document's body: `old` blocks from `first` are now
 * `now` blocks (for the layout). first < 0: nothing. */
struct dx_change {
    int first, old, now;
};

struct dx_edit;

struct dx_edit *dx_edit_new(struct docx *d);            /* NULL without memory */
void dx_edit_free(struct dx_edit *e);

/* The paragraph with that uid, or NULL. Good only until the next change. */
const struct dx_block *dx_find(const struct docx *d, int uid);
/* The first paragraph that may be changed at or after body block `from`; 0 if none. */
int dx_first_editable(struct dx_edit *e, int from);
int dx_can_edit(struct dx_edit *e, int uid);
int dx_length(const struct docx *d, int uid);
uint32_t dx_char(const struct docx *d, int uid, int off);

/* Characters [from, to) of a paragraph become the nins in ins ('\n': a line break). */
int dx_replace(struct dx_edit *e, int uid, int from, int to, const uint32_t *ins, int nins, struct dx_pos *cur,
               struct dx_change *ch);
/* Enter, with [from, to) rubbed out first. An empty list item leaves the list instead. */
int dx_enter(struct dx_edit *e, int uid, int from, int to, struct dx_pos *cur, struct dx_change *ch);
/* Backspace at a paragraph's start: out of its list, else onto the one before. */
int dx_join(struct dx_edit *e, int uid, struct dx_pos *cur, struct dx_change *ch);
/* Delete at a paragraph's end: the next one comes up. */
int dx_join_next(struct dx_edit *e, int uid, struct dx_pos *cur, struct dx_change *ch);

/* RUN_BOLD, RUN_ITALIC or RUN_UNDERLINE, on or off. With nothing selected
 * (from == to): the word the cursor is inside, else what's typed next (then
 * ch->first < 0: nothing has changed yet). */
int dx_toggle(struct dx_edit *e, int uid, int from, int to, int flag, struct dx_pos *cur, struct dx_change *ch);
/* The RUN_ bits of what's selected, or of what would be typed at `from`. */
unsigned dx_flags(struct dx_edit *e, int uid, int from, int to);
/* The cursor moved: a Bold that was waiting for typing is forgotten. */
void dx_moved(struct dx_edit *e);

/* 0: ordinary text; 1, 2: a heading. */
int dx_heading(struct dx_edit *e, int uid, int level, struct dx_pos *cur, struct dx_change *ch);
/* 0: no list; 1: bullets; 2: numbers. */
int dx_list(struct dx_edit *e, int uid, int kind, struct dx_pos *cur, struct dx_change *ch);
int dx_list_of(const struct docx *d, int uid);

int dx_undo(struct dx_edit *e, struct dx_pos *cur, struct dx_change *ch);
int dx_redo(struct dx_edit *e, struct dx_pos *cur, struct dx_change *ch);
int dx_can_undo(const struct dx_edit *e);
int dx_can_redo(const struct dx_edit *e);
int dx_dirty(const struct dx_edit *e);
void dx_saved(struct dx_edit *e);

/* The .docx to write: malloc'd, *len bytes. It has been read back and holds the
 * same text; NULL if not (nothing should be written then). */
uint8_t *dx_save(struct dx_edit *e, size_t *len);
/* A new, empty document (A4). */
uint8_t *dx_blank(size_t *len);

#endif

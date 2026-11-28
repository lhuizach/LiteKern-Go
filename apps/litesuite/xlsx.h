/* A spreadsheet (.xlsx) read into memory, changed a cell at a time, and written
 * back. The rule (docs/LITESUITE-PLAN.md): only what was changed is written
 * differently. Each sheet's XML is kept as it was; saving copies it, writing
 * anew only the cells that were changed (and formulas whose answer that moved),
 * and copies every other part of the zip. No calls to the system here.
 *
 * Text is UTF-8. Rows and columns count from 0. */
#ifndef LITESUITE_XLSX_H
#define LITESUITE_XLSX_H

#include "zip.h"

#include <stddef.h>
#include <stdint.h>

#define XL_MAX_ROWS 1048576
#define XL_MAX_COLS 16384
#define XL_TEXT_MAX 32767               /* bytes in a cell, as Excel's limit */

enum xl_type { XL_EMPTY, XL_NUMBER, XL_STRING, XL_BOOL, XL_ERROR };

struct xl_value {
    uint8_t type;
    double num;                         /* XL_NUMBER, XL_BOOL */
    char *str;                          /* XL_STRING, XL_ERROR (malloc'd) */
};

/* What was put in a cell. */
struct xl_content {
    char *formula;                      /* without the '='; NULL: none */
    struct xl_value value;              /* what it shows (a formula's: its answer) */
    uint16_t style;                     /* which of the workbook's cell formats */
};

#define XL_LOCKED  1                    /* part of an array formula or a data table */
#define XL_MASTER  2                    /* holds the text of a shared formula */
#define XL_CANT    4                    /* a formula LiteSuite can't work out */
#define XL_MOVED   8                    /* its answer isn't what it was when opened */
#define XL_NOVALUE 16                   /* the file gave no answer for its formula */

struct xl_cell {
    int row, col;
    struct xl_content now;
    struct xl_content *was;             /* as in the file, once changed; else NULL */
    struct xl_value filed;              /* the file's answer for its formula */
    struct xl_value first;              /* our own answer when the file was opened */
    uint32_t from, to;                  /* its element in the sheet's XML; to 0: not in it */
    uint32_t f_from, f_to;              /* ... and its <f> */
    int32_t shared;                     /* the shared formula it belongs to, or -1 */
    uint8_t flags;
    uint8_t state;                      /* while working formulas out */
};

struct xl_row {
    int row;
    struct xl_cell **cell;              /* by column */
    int n, cap;
    uint32_t from, to;                  /* its element; to 0: not in the file */
};

struct xl_cols {
    int first, last;
    float width;                        /* in characters; <= 0: as usual */
    uint8_t hidden;
};

struct xl_range {
    int r0, c0, r1, c1;
};

struct xl_sheet {
    char name[128];
    char part[200];
    char *xml;
    size_t len;
    struct xl_row *row;                 /* by row */
    int nrow, cap_row;
    struct xl_cols *cols;
    int ncols;
    struct xl_range *merge;
    int nmerge;
    struct xl_range *lock;              /* array formulas' and data tables' cells */
    int nlock;
    struct xl_cell **master;            /* the shared formulas' first cells, by number */
    int nmaster;
    float default_width;
    int rows, columns;                  /* one past the last used */
    int hidden;
    int has_drawing;                    /* charts or pictures, which aren't shown */
    int implicit;                       /* some rows or cells don't say where they are */
    int changed;                        /* some cell has `was` */
};

/* One cell format: what LiteSuite shows of it. */
struct xl_style {
    int numfmt;
    uint8_t bold, align;                /* align: 0 by what's in it, 1 left, 2 centre, 3 right */
    uint32_t colour, fill;              /* 0x00RRGGBB, or XL_NO_COLOUR */
    char *added;                        /* its XML, if LiteSuite made it */
};
#define XL_NO_COLOUR 0xff000000u

struct xl_numfmt {
    int id;
    char code[96];
};

struct xl_undo;

struct xl_book {
    uint8_t *file;
    struct zip zip;
    struct xl_sheet *sheet;
    int nsheet;
    struct xl_style *style;
    int nstyle, file_styles;            /* the first file_styles are the file's */
    struct xl_numfmt *numfmt;
    int nnumfmt;
    char *styles_xml;
    size_t styles_len;
    int date1904;
    int cells;                          /* in all the sheets */
    int formulas_in_file;
    int active;                         /* the sheet it was saved showing */
    /* changes */
    struct xl_undo *undo;
    int nundo, nredo, cap_undo;
    long serial, saved_serial, next_serial;
    int rings;                          /* formulas needing their own answer */
};

/* Reads a file of len bytes. It takes `file` (malloc'd) over, success or not.
 * NULL with *why (for the user) if it can't. busy (may be NULL) is called now
 * and then. */
struct xl_book *xl_open(uint8_t *file, size_t len, const char **why, void (*busy)(void));
void xl_close(struct xl_book *b);

/* The cell there, or NULL. */
struct xl_cell *xl_get(const struct xl_sheet *s, int row, int col);
/* A merged cell's top left one; any other cell stays where it is. */
void xl_anchor(const struct xl_sheet *s, int *row, int *col, struct xl_range *covers);

/* What a cell shows, with its number format (UTF-8, cut to fit). */
void xl_shown(const struct xl_book *b, const struct xl_cell *c, char *out, int room);
/* What typing in it would give back: "=A1*2", "12.5", "27/11/2026" (UTF-8). */
void xl_entry(const struct xl_book *b, const struct xl_cell *c, char *out, int room);

#define XL_BAD_FORMULA (-1)             /* it isn't finished, or isn't one */
#define XL_UNKNOWN     (-2)             /* a function LiteSuite hasn't got */
#define XL_CIRCULAR    (-3)             /* it would need its own answer */
#define XL_CANT_CHANGE (-4)
#define XL_NOMEM       (-5)
#define XL_TOO_MUCH    (-6)

/* Puts what was typed (UTF-8) into a cell: a number, date, TRUE/FALSE, "=..."
 * or text; "" empties it. 1 if the sheet changed, 0 if it already said that,
 * else one of the above (and nothing has changed). */
int xl_set(struct xl_book *b, int sheet, int row, int col, const char *typed);

/* 1, with where it happened, or 0 when there's nothing to undo or redo. */
int xl_undo(struct xl_book *b, int *sheet, int *row, int *col);
int xl_redo(struct xl_book *b, int *sheet, int *row, int *col);
int xl_can_undo(const struct xl_book *b);
int xl_can_redo(const struct xl_book *b);
int xl_dirty(const struct xl_book *b);
void xl_saved(struct xl_book *b);

/* The .xlsx to write: malloc'd, *len bytes. It has been read back and holds the
 * same cells; NULL if not (nothing should be written then). */
uint8_t *xl_save(struct xl_book *b, size_t *len, void (*busy)(void));
/* A new, empty workbook with one sheet. */
uint8_t *xl_blank(size_t *len);

/* "A", "Z", "AA"... */
void xl_column_name(int col, char *out);

#endif

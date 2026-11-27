/* A Word document read into memory: its paragraphs, tables and pictures, with
 * each piece of text's look worked out from the styles. Reading only; the
 * file is never written. What LiteSuite can't show becomes a DX_NOTE block
 * saying so. */
#ifndef LITESUITE_DOCX_H
#define LITESUITE_DOCX_H

#include "zip.h"

#include <stddef.h>
#include <stdint.h>

#define RUN_BOLD      1
#define RUN_ITALIC    2
#define RUN_UNDERLINE 4
#define RUN_STRIKE    8
#define RUN_SUPER     16
#define RUN_SUB       32
#define RUN_CAPS      64
#define RUN_LINK      128

#define DX_NO_COLOUR  0xff000000u

enum dx_align { DX_LEFT, DX_CENTRE, DX_RIGHT };

struct dx_run {
    uint32_t start, len;        /* in docx.text */
    uint16_t half_points;       /* the size, in half points */
    uint16_t flags;
    uint32_t colour, back;      /* 0x00RRGGBB, or DX_NO_COLOUR */
};

enum dx_kind { DX_PARA, DX_TABLE, DX_IMAGE, DX_NOTE, DX_RULE };

struct dx_block;
struct dx_blocks {
    struct dx_block *v;
    int n, cap;
};

struct dx_cell {
    struct dx_blocks blocks;
    int span;                   /* columns it covers */
    int merged_up;              /* the cell above carries on into it */
    uint32_t fill;
};

struct dx_row {
    struct dx_cell *cell;
    int ncells;
};

struct dx_table {
    int *col;                   /* the columns' widths, in twips */
    int ncols;
    struct dx_row *row;
    int nrows;
};

struct dx_block {
    int kind;
    /* DX_PARA */
    int first_run, nruns;
    int align;
    int left, first, right;     /* indents, twips; first: the first line's, may be less than 0 */
    int before, after;          /* space above and below, twips */
    int spacing;                /* between lines, 240ths of single */
    int half_points;            /* its own size: an empty paragraph's height */
    uint32_t back;
    char label[24];             /* a list's bullet or number, UTF-8 */
    /* DX_TABLE */
    struct dx_table *table;
    /* DX_IMAGE: its index in docx.image, and the size it was given (0: none) */
    int image;
    int width_emu, height_emu;
    /* DX_NOTE */
    const char *note;
};

struct dx_image {
    char part[160];             /* its name in the zip */
};

struct docx {
    uint8_t *file;
    struct zip zip;
    uint32_t *text;
    size_t ntext, cap_text;
    struct dx_run *run;
    int nrun, cap_run;
    struct dx_blocks body;
    struct dx_image *image;
    int nimage, cap_image;
    int nblocks;                /* all of them, tables' included */
    int cut;                    /* it was too long: only the start is here */
};

/* Reads a .docx file of len bytes. It takes `file` (malloc'd) over, success or
 * not. NULL with *why (for the user) if it can't. */
struct docx *docx_open(uint8_t *file, size_t len, const char **why);
void docx_close(struct docx *d);

#endif

/* A Word document read into memory: its paragraphs, tables and pictures, with
 * each piece of text's look worked out from the styles. What LiteSuite can't
 * show becomes a DX_NOTE block saying so. Changing it is dxedit.h's job: for
 * that the document's XML is kept, with where each paragraph is in it. */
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
    int uid;                    /* its own number, which stays with it */
    /* DX_PARA that may be changed: which paragraph of the file it came from (-1:
     * none, it can't be), and its XML once it's not the file's any more */
    int src;
    char *xml;
    int num, level;             /* the list it's in (num 0: none) */
    int style;                  /* a heading's level, 0 for other text */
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

/* A paragraph's place in word/document.xml: [from, to). */
struct dx_source {
    uint32_t from, to;
};

/* The parts that changing a document may add to. */
enum dx_part { DX_STYLES, DX_NUMBERING, DX_RELS, DX_TYPES, DX_PARTS };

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
    char *doc;                  /* word/document.xml as it is in the file */
    size_t doc_len;
    struct dx_source *src;      /* in the file's order; they don't overlap */
    int nsrc, cap_src;
    char *part[DX_PARTS];       /* a changed (or new) part, else NULL */
    int uids;
    int generation;             /* goes up when dx_compact moves the text */
    struct reader *reader;      /* the styles and lists, to read a changed paragraph with */
};

/* Reads a .docx file of len bytes. It takes `file` (malloc'd) over, success or
 * not. NULL with *why (for the user) if it can't. */
struct docx *docx_open(uint8_t *file, size_t len, const char **why);
void docx_close(struct docx *d);

/* For dxedit.c: */
extern const char *const dx_part_names[DX_PARTS];
/* One paragraph's XML, read as the file's were, into *out (its text and runs go
 * on the end of the document's). 0, or -1 if it isn't one plain paragraph. */
int dx_parse_para(struct docx *d, const char *xml, size_t len, struct dx_block *out);
/* The lists' numbers again, through the whole document. */
void dx_renumber(struct docx *d);
/* A part as it now is (malloc'd, a NUL after it), or NULL if there's none. */
char *dx_part_text(struct docx *d, int which);
/* A new version of it (malloc'd; taken over). The styles and lists are read again. */
void dx_part_set(struct docx *d, int which, char *text);
/* A style's id by its name ("heading 1": the same in every language's Word). */
int dx_style_named(struct docx *d, const char *name, char *id, int room);
int dx_style_exists(struct docx *d, const char *id);
/* 0: not a list, 1: bullets, 2: numbers. */
int dx_list_kind(struct docx *d, int num, int level);
/* The highest ids numbering.xml uses. */
void dx_list_ids(struct docx *d, int *abstract, int *num);
/* Drops the text and runs that nothing uses any more. 0, or -1 (no memory). */
int dx_compact(struct docx *d);

#endif

/* LiteSuite's PDF reading (docs/LITESUITE-PLAN.md, phase 5). MuPDF's mutool, in the phone's Alpine sandbox,
 * draws one page at a time into a picture; nothing of MuPDF is part of LiteSuite. The tool runs on the side:
 * call pdf_tick() from a timer while pdf_busy().
 *
 * The PDF and the page's picture are copies in /dev/shm (memory), removed by pdf_close(): the tool can't
 * reach the phone's data disk. LKX_PDF_TOOL names a program to run in mutool's place (the PC tests). */
#ifndef LITESUITE_PDF_H
#define LITESUITE_PDF_H

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

enum pdf_news { PDF_NOTHING, PDF_COUNTED, PDF_PAGE, PDF_PAGE_FAILED, PDF_CANT };

struct pdf {
    int pages;                  /* 0 until counted */
    int page, zoom;             /* the page wanted (from 1) and how many screen widths wide */
    int width;                  /* the screen's */
    uint32_t *px;               /* the picture showing, 0x00RRGGBB; may be the page before until the new one is in */
    int w, h;
    int shown_page, shown_zoom; /* what px is */
    int x, y;                   /* how far it's moved */
    int failed;                 /* the wanted page couldn't be drawn */
    pid_t pid;                  /* the tool, while it runs */
    int job, job_page, job_zoom;
    uint32_t started;
};

/* Is there anything to draw PDFs with? */
int pdf_available(void);
/* Takes a copy of the file and starts counting its pages. 0, or -1 with *why. */
int pdf_open(struct pdf *p, const void *bytes, size_t n, int width, uint32_t now, const char **why);
/* Looks at the tool; starts the next picture when one is wanted. *why is set with PDF_CANT. */
enum pdf_news pdf_tick(struct pdf *p, uint32_t now, const char **why);
int pdf_busy(const struct pdf *p);
void pdf_goto(struct pdf *p, int page);
void pdf_set_zoom(struct pdf *p, int zoom);
void pdf_set_width(struct pdf *p, int width);
/* Moves the picture by a drag, held inside a view of w x h. */
void pdf_pan(struct pdf *p, int dx, int dy, int w, int h);
void pdf_close(struct pdf *p);

/* A binary PPM (P6, 8 bits) as pixels; the caller frees them. NULL if it isn't one. */
uint32_t *pdf_ppm_read(const uint8_t *data, size_t n, int *w, int *h);

#endif

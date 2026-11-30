/* LiteSuite's PDF reading on its own, with fake-mutool.py as the tool (tests/litesuite/test.sh). */
#include "pdf.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static uint32_t now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)(t.tv_sec * 1000 + t.tv_nsec / 1000000);
}

/* Ticks until there's nothing left to do; returns the news that came, a bit each. */
static unsigned settle(struct pdf *p, const char **why)
{
    unsigned seen = 0;
    uint32_t t0 = now_ms();
    while (pdf_busy(p) && now_ms() - t0 < 20000) {
        enum pdf_news n = pdf_tick(p, now_ms(), why);
        seen |= 1u << n;
        if (n == PDF_CANT)
            break;
        usleep(2000);
    }
    return seen;
}

static void ppm(const char *text, size_t n, int good)
{
    uint8_t *copy = malloc(n ? n : 1);          /* its own size, so reading past it is caught */
    memcpy(copy, text, n);
    int w = 0, h = 0;
    uint32_t *px = pdf_ppm_read(copy, n, &w, &h);
    CHECK(!!px == good);
    free(px);
    free(copy);
}

int main(void)
{
#define PPM(s, good) ppm(s, sizeof(s) - 1, good)
    PPM("P6\n2 1\n255\nabcdef", 1);
    PPM("P6\n# a comment\n2 1\n255\nabcdef", 1);
    PPM("P6\n2 1\n255\nabcde", 0);              /* cut short */
    PPM("P5\n2 1\n255\nabcdef", 0);
    PPM("P6\n0 1\n255\n", 0);
    PPM("P6\n-2 1\n255\nabcdef", 0);
    PPM("P6\n99999999999 99999999999\n255\nab", 0);
    PPM("P6\n8192 8192\n255\nab", 0);
    PPM("P6\n2 1\n65535\nabcdefabcdef", 0);
    PPM("P6\n2 1\n255", 0);
    PPM("P6", 0);
    PPM("", 0);
    int w, h;
    uint32_t *px = pdf_ppm_read((const uint8_t *)"P6\n2 1\n255\n\x01\x02\x03\xff\x80\x00", 17, &w, &h);
    CHECK(px && w == 2 && h == 1 && px[0] == 0x010203 && px[1] == 0xff8000);
    free(px);
    static const char full[] = "P6\n3 2\n255\nabcdefghijklmnopqr";
    for (size_t n = 0; n < sizeof(full) - 1; n++)
        ppm(full, n, 0);

    struct pdf p;
    memset(&p, 0, sizeof(p));
    const char *why = 0;
    static const char three[] = "%PDF-1.5 pages=3 bad=3 ";
    CHECK(pdf_available());
    CHECK(!pdf_open(&p, three, sizeof(three) - 1, 240, now_ms(), &why));
    CHECK(pdf_busy(&p));
    unsigned seen = settle(&p, &why);
    CHECK(seen & (1u << PDF_COUNTED));
    CHECK(seen & (1u << PDF_PAGE));
    CHECK(p.pages == 3 && p.shown_page == 1 && p.w == 240 && p.h == 339 && p.px);

    pdf_goto(&p, 0);
    pdf_goto(&p, 4);
    CHECK(p.page == 1 && !pdf_busy(&p));
    pdf_goto(&p, 2);
    settle(&p, &why);
    CHECK(p.shown_page == 2);

    pdf_set_zoom(&p, 3);
    CHECK(p.zoom == 1);
    pdf_set_zoom(&p, 2);
    settle(&p, &why);
    CHECK(p.w == 480 && p.shown_zoom == 2);
    pdf_pan(&p, -10000, -10000, 240, 400);
    CHECK(p.x == 240 && p.y == p.h - 400);
    pdf_pan(&p, 10000, 10000, 240, 400);
    CHECK(!p.x && !p.y);
    pdf_pan(&p, -50, -50, 1000, 1000);          /* smaller than the view: it doesn't move */
    CHECK(!p.x && !p.y);

    /* changing the page while one is being drawn: the late one is thrown away */
    pdf_set_zoom(&p, 1);
    pdf_tick(&p, now_ms(), &why);
    CHECK(p.pid > 0);
    pdf_goto(&p, 1);
    settle(&p, &why);
    CHECK(p.shown_page == 1 && p.shown_zoom == 1);

    pdf_goto(&p, 3);                            /* one that can't be drawn: the old picture stays */
    seen = settle(&p, &why);
    CHECK(seen & (1u << PDF_PAGE_FAILED));
    CHECK(p.failed && p.shown_page == 1 && p.px && !pdf_busy(&p));
    pdf_goto(&p, 2);
    settle(&p, &why);
    CHECK(!p.failed && p.shown_page == 2);

    /* too long: stopped */
    pdf_goto(&p, 1);
    pdf_tick(&p, 1000, &why);
    CHECK(pdf_tick(&p, 1000 + 61000, &why) == PDF_PAGE_FAILED || p.shown_page == 1);

    pdf_close(&p);
    CHECK(!p.px && !p.pid && access("/dev/shm/lkx-pdf.pdf", F_OK));

    CHECK(!pdf_open(&p, "%PDF-BROKEN", 11, 240, now_ms(), &why));
    seen = settle(&p, &why);
    CHECK((seen & (1u << PDF_CANT)) && why);
    pdf_close(&p);

    static const char many[] = "%PDF- pages=500 ";
    CHECK(!pdf_open(&p, many, sizeof(many) - 1, 240, now_ms(), &why));
    pdf_close(&p);                              /* closed while counting */
    CHECK(access("/dev/shm/lkx-pdf.pdf", F_OK) && access("/dev/shm/lkx-pdf.txt", F_OK));

    printf("pdf: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}

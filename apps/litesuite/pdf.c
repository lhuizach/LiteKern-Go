/* LiteSuite's PDF reading: see pdf.h. */
#include "pdf.h"

#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define ENTER "/extras/enter.sh"
#define MUTOOL "/usr/bin/mutool"                    /* inside the sandbox */
#define MUTOOL_OUTSIDE "/extras/alpine" MUTOOL
#define COPY "/dev/shm/lkx-pdf.pdf"                 /* /dev is the same inside the sandbox */
#define PICTURE "/dev/shm/lkx-pdf.ppm"
#define ANSWER "/dev/shm/lkx-pdf.txt"
#define TIMEOUT_MS 60000u
#define MAX_ZOOM 2
#define TALLEST 4                                   /* a page's picture is at most this many times its width tall */
#define MAX_SIDE 8192

enum { JOB_NONE, JOB_COUNT, JOB_DRAW };

int pdf_available(void)
{
    return getenv("LKX_PDF_TOOL") || !access(MUTOOL_OUTSIDE, X_OK);
}

/* Starts mutool with these arguments, what it prints going to out (or nowhere). */
static pid_t run(char *const args[], const char *out)
{
    const char *stand_in = getenv("LKX_PDF_TOOL");
    char *argv[16];
    int n = 0;
    if (stand_in) {
        argv[n++] = (char *)stand_in;
    } else {
        argv[n++] = ENTER;
        argv[n++] = MUTOOL;
    }
    for (int i = 0; args[i] && n < 15; i++)
        argv[n++] = args[i];
    argv[n] = 0;
    pid_t pid = fork();
    if (pid)
        return pid;
    setsid();                                       /* so all of it can be stopped */
    int in = open("/dev/null", O_RDONLY);
    int to = open(out ? out : "/dev/null", O_WRONLY | O_CREAT | O_TRUNC, 0600);
    int log = open("/tmp/lkx-pdf.log", O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (in >= 0)
        dup2(in, 0);
    if (to >= 0)
        dup2(to, 1);
    if (log >= 0)
        dup2(log, 2);
    for (int fd = 3; fd < 64; fd++)
        close(fd);
    execv(argv[0], argv);
    _exit(127);
}

static void stop(struct pdf *p)
{
    if (p->pid > 0) {
        if (kill(-p->pid, SIGKILL))
            kill(p->pid, SIGKILL);                  /* it hasn't made its own group yet */
        waitpid(p->pid, 0, 0);
    }
    p->pid = 0;
    p->job = JOB_NONE;
}

static uint8_t *whole_file(const char *path, size_t max, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    uint8_t *data = 0;
    long size = !fseek(f, 0, SEEK_END) ? ftell(f) : -1;
    if (size >= 0 && (size_t)size <= max && !fseek(f, 0, SEEK_SET) && (data = malloc((size_t)size + 1))) {
        if (fread(data, 1, (size_t)size, f) == (size_t)size) {
            data[size] = 0;
            *len = (size_t)size;
        } else {
            free(data);
            data = 0;
        }
    }
    fclose(f);
    return data;
}

/* A number of the PPM's heading, after any spaces and comments; -1 if there's none. */
static int number(const uint8_t *d, size_t n, size_t *i)
{
    while (*i < n && (d[*i] == ' ' || d[*i] == '\n' || d[*i] == '\r' || d[*i] == '\t' || d[*i] == '#')) {
        if (d[*i] == '#')
            while (*i < n && d[*i] != '\n')
                (*i)++;
        else
            (*i)++;
    }
    int v = -1;
    while (*i < n && d[*i] >= '0' && d[*i] <= '9' && v < 100000) {
        v = (v < 0 ? 0 : v * 10) + (d[*i] - '0');
        (*i)++;
    }
    return v;
}

uint32_t *pdf_ppm_read(const uint8_t *d, size_t n, int *w, int *h)
{
    size_t i = 2;
    if (n < 2 || d[0] != 'P' || d[1] != '6')
        return 0;
    int wide = number(d, n, &i), tall = number(d, n, &i), top = number(d, n, &i);
    if (wide < 1 || tall < 1 || wide > MAX_SIDE || tall > MAX_SIDE || top != 255 || i >= n)
        return 0;
    i++;                                            /* the one space before the pixels */
    size_t count = (size_t)wide * (size_t)tall;
    if (n - i < count * 3)
        return 0;
    uint32_t *px = malloc(count * sizeof(*px));
    if (!px)
        return 0;
    for (size_t k = 0; k < count; k++, i += 3)
        px[k] = (uint32_t)d[i] << 16 | (uint32_t)d[i + 1] << 8 | d[i + 2];
    *w = wide;
    *h = tall;
    return px;
}

static void remove_copies(void)
{
    unlink(COPY);
    unlink(PICTURE);
    unlink(ANSWER);
}

void pdf_close(struct pdf *p)
{
    stop(p);
    free(p->px);
    memset(p, 0, sizeof(*p));
    remove_copies();
}

int pdf_open(struct pdf *p, const void *bytes, size_t n, int width, uint32_t now, const char **why)
{
    pdf_close(p);
    int fd = open(COPY, O_WRONLY | O_CREAT | O_EXCL, 0600);
    size_t done = 0;
    while (fd >= 0 && done < n) {
        ssize_t k = write(fd, (const uint8_t *)bytes + done, n - done);
        if (k <= 0)
            break;
        done += (size_t)k;
    }
    if (fd >= 0)
        close(fd);
    if (fd < 0 || done != n) {
        remove_copies();
        *why = "There isn't enough memory.";
        return -1;
    }
    p->page = p->zoom = 1;
    p->width = width;
    char *args[] = { "show", COPY, "trailer/Root/Pages/Count", 0 };
    p->pid = run(args, ANSWER);
    if (p->pid < 0) {
        p->pid = 0;
        remove_copies();
        *why = "The PDF reader couldn't be started.";
        return -1;
    }
    p->job = JOB_COUNT;
    p->started = now;
    return 0;
}

static void start_picture(struct pdf *p, uint32_t now)
{
    char wide[16], tall[16], page[16];
    snprintf(wide, sizeof(wide), "%d", p->width * p->zoom);
    snprintf(tall, sizeof(tall), "%d", p->width * p->zoom * TALLEST);
    snprintf(page, sizeof(page), "%d", p->page);
    char *args[] = { "draw", "-q", "-F", "ppm", "-w", wide, "-h", tall, "-o", PICTURE, COPY, page, 0 };
    unlink(PICTURE);
    p->job_page = p->page;
    p->job_zoom = p->zoom;
    p->started = now;
    p->pid = run(args, 0);
    if (p->pid < 0) {
        p->pid = 0;
        p->failed = 1;
        return;
    }
    p->job = JOB_DRAW;
}

static int wants_picture(const struct pdf *p)
{
    return p->pages && !p->failed && (p->shown_page != p->page || p->shown_zoom != p->zoom);
}

int pdf_busy(const struct pdf *p)
{
    return p->job != JOB_NONE || wants_picture(p);
}

enum pdf_news pdf_tick(struct pdf *p, uint32_t now, const char **why)
{
    if (p->job == JOB_NONE) {
        if (wants_picture(p)) {
            start_picture(p, now);
            if (p->failed)
                return PDF_PAGE_FAILED;
        }
        return PDF_NOTHING;
    }
    int status = 0;
    pid_t ended = waitpid(p->pid, &status, WNOHANG);
    int late = !ended && now - p->started > TIMEOUT_MS;
    if (!ended && !late)
        return PDF_NOTHING;
    int ok = ended == p->pid && WIFEXITED(status) && !WEXITSTATUS(status);
    int job = p->job;
    if (late) {
        stop(p);
    } else {
        p->pid = 0;
        p->job = JOB_NONE;
    }
    size_t len = 0;
    if (job == JOB_COUNT) {
        uint8_t *text = ok ? whole_file(ANSWER, 4096, &len) : 0;
        int count = text ? atoi((const char *)text) : 0;
        free(text);
        unlink(ANSWER);
        if (count < 1 || count > 100000) {
            *why = late ? "It took too long to open." : "It's damaged, or it needs a password.";
            return PDF_CANT;
        }
        p->pages = count;
        start_picture(p, now);
        return PDF_COUNTED;
    }
    /* a picture the user has moved on from is thrown away, and the next one started by the next tick */
    if (p->job_page != p->page || p->job_zoom != p->zoom) {
        unlink(PICTURE);
        return PDF_NOTHING;
    }
    uint8_t *data = ok ? whole_file(PICTURE, (size_t)MAX_SIDE * MAX_SIDE, &len) : 0;
    int w = 0, h = 0;
    uint32_t *px = data ? pdf_ppm_read(data, len, &w, &h) : 0;
    free(data);
    unlink(PICTURE);
    if (!px) {
        p->failed = 1;
        return PDF_PAGE_FAILED;
    }
    free(p->px);
    p->px = px;
    p->w = w;
    p->h = h;
    p->shown_page = p->page;
    p->shown_zoom = p->zoom;
    p->x = p->y = 0;
    return PDF_PAGE;
}

void pdf_goto(struct pdf *p, int page)
{
    if (page < 1 || page > p->pages || page == p->page)
        return;
    p->page = page;
    p->failed = 0;
}

void pdf_set_zoom(struct pdf *p, int zoom)
{
    if (zoom < 1 || zoom > MAX_ZOOM || zoom == p->zoom)
        return;
    p->zoom = zoom;
    p->failed = 0;
}

void pdf_set_width(struct pdf *p, int width)
{
    if (width == p->width)
        return;
    p->width = width;
    p->shown_page = 0;
    p->failed = 0;
}

static int held_in(int at, int picture, int view)
{
    int most = picture - view;
    return most <= 0 || at < 0 ? 0 : at > most ? most : at;
}

void pdf_pan(struct pdf *p, int dx, int dy, int w, int h)
{
    p->x = held_in(p->x - dx, p->w, w);
    p->y = held_in(p->y - dy, p->h, h);
}

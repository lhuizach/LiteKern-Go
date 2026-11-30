/* LiteSuite: LiteKern Go's app for documents (docs/LITESUITE-PLAN.md): plain
 * text (.txt, .md, .csv and anything else that is text), Word documents
 * (.docx: docx.c reads them, dxedit.c changes them, page.c lays them out),
 * spreadsheets (.xlsx: xlsx.c, formula.c, and sheetui.c on the screen) and
 * PDFs, to read only (pdf.c: MuPDF's tool in the sandbox draws each page).
 * In a Word document: tap to place the cursor; hold on a word to select it and
 * drag for more, within its paragraph.
 *
 * Home lists the files opened lately, with New and "Open from Files". A file
 * opens to read; Edit gives a cursor and the keyboard. Files opens documents
 * here (k86_take_open), and Back from one of those returns to it.
 *
 * Never damage a file: the first save of a file LiteSuite didn't make goes to
 * a copy, "Name (edited).txt" (or .docx, .xlsx). Closing the app with changes writes them to
 * "Name (unsaved).txt". Files sent from a PC (over the USB cable,
 * lkx-usb-files, or tools/push-doc.sh) wait in /extras/inbox and are moved
 * into Documents.
 *
 * Log lines ("user: litesuite: ...") are for the tests; they never carry
 * anything written in a document. */
#include "buf.h"
#include "doc.h"
#include "docx.h"
#include "dxedit.h"
#include "page.h"
#include "pdf.h"
#include "sheetui.h"
#include "kernel/errno.h"
#include "kernel/text.h"
#include "kernel/theme.h"
#include "kernel/widget.h"
#include "sdk/kern86.h"

#include <dirent.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define T() theme_get()
#define BAR_H 96                        /* our own bar along the top, like Files' */
#define BAR_D 72
#define TOOL_H 96                       /* the editor's tools, above the keyboard */
#define MARGIN 28
#define LINE_GAP 8
#define PAD_TOP 16                      /* above the first line */
#define TAP_SLOP 24
#define GLIDE_MS 16
#define TOAST_MS 3500
#define SIZE_LIMIT (10u * 1024 * 1024)
#define WORD_LIMIT (30u * 1024 * 1024)  /* a Word file: mostly its pictures */
#define INBOX "/extras/inbox"
#define STATE_FILE "litesuite.dat"
#define MAX_RECENT 7
#define MAX_MADE 100
#define ROW_H 104
#define PICK_MS 450                     /* a finger held still picks the word */
#define KEYS 9                          /* a spreadsheet's row of formula buttons */
#define PDF_TICK_MS 60
#define SWIPE 120                       /* a PDF one screen wide: this far sideways turns the page */

enum page { P_HOME, P_DOC, P_WORD, P_SHEET, P_PDF, P_CANT };
enum { B_NONE, B_BACK, B_ACTION, B_NEWDOC, B_NEWSHEET, B_NEW, B_FILES, B_UNDO, B_REDO, B_LEFT, B_RIGHT, B_BOLD,
       B_ITALIC, B_UNDER, B_STYLE, B_LIST, B_PREV, B_NEXT, B_ZOOM, B_KEY /* + n */, B_ROW = B_KEY + KEYS /* + n */ };
enum sheet { NO_SHEET, ASK_SAVE };
enum after { AFTER_NOTHING, AFTER_VIEW, AFTER_OPEN };

struct place {
    int vol;
    char dir[K86_PATH_MAX];
    char name[K86_NAME_MAX];
};

static struct k86_window win;
static struct gfx_surface canvas;
static enum page page = P_HOME;

static struct {
    struct place at;
    struct doc_format format;
    struct buf buf;
    int untitled;                       /* new, never saved: no place yet */
    int from_files;                     /* Back returns there */
    struct docx *word;                  /* P_WORD: the Word document, and as it's laid out */
    struct page_layout *layout;
    struct dx_edit *edit;               /* once Edit has been tapped */
    struct dx_pos pos;                  /* the cursor in it */
    int anchor;                         /* the selection's other end in that paragraph, or -1 */
    struct xl_book *book;               /* P_SHEET: the spreadsheet */
} doc;
static struct sheet_ui grid;            /* ... as it's on the screen */
static struct pdf pdf;                  /* P_PDF */
static int ring;                        /* the loading ring is on for a PDF */
static int editing, keyboard;
static size_t cursor;
static int want_x = -1;                 /* up and down keep to this */

static char cant_name[K86_NAME_MAX], cant_why[128];

static struct place recent[MAX_RECENT], made[MAX_MADE];
static int nrecent, nmade;
static int home_vol;
static char home_dir[K86_PATH_MAX] = "/";

static enum sheet sheet;
static enum after after;
static struct k86_open_request next_open;
static int naming;                      /* the "Save as" dialog */
static struct wg_dialog dialog;

static char toast[160];
static uint32_t toast_until;

static int scroll, vel, glide, pressed, dragged, press_x, press_y, press_scroll, last_y, last_x, vel_x;
static uint32_t last_move;
static int held;                        /* the button under the finger */
static uint32_t down_since;             /* a finger down on a Word document's text */
static int may_pick, picking, pick_from, pick_to;

static void draw(void);
static void still_here(void);
static int unsaved(void);

/* --- the files on the disk ------------------------------------------------------------ */

static void join(char *out, size_t room, const char *dir, const char *name)
{
    snprintf(out, room, "%s%s%s", dir, dir[0] && dir[strlen(dir) - 1] == '/' ? "" : "/", name);
}

static int exists(int vol, const char *dir, const char *name)
{
    char nothing;
    return k86_read(vol, dir, name, &nothing, 0) != -ENOENT;
}

/* A copy's name that nothing has yet. */
static int free_copy_name(int vol, const char *dir, const char *name, const char *tag, char *out)
{
    for (int n = 1; n < 100; n++) {
        doc_copy_name(name, tag, n, out, K86_NAME_MAX);
        if (!exists(vol, dir, out))
            return 0;
    }
    return -EEXIST;
}

static int documents_folder(char *out, size_t room)
{
    int err = k86_create(home_vol, home_dir, "Documents", 1);
    join(out, room, home_dir, "Documents");
    return err == -EEXIST ? 0 : err < 0 ? err : 0;
}

static const char *disk_why(int err)
{
    return err == -ENOSPC ? "The disk is full." : err == -EROFS ? "This disk is read-only."
         : err == -EACCES ? "You aren't allowed to change that." : "The disk reported an error.";
}

/* --- what's remembered: recent files, and the ones LiteSuite made ---------------------- */

static int same_place(const struct place *a, const struct place *b)
{
    return a->vol == b->vol && !strcmp(a->dir, b->dir) && !strcmp(a->name, b->name);
}

static void list_add(struct place *list, int *n, int max, const struct place *p)
{
    int i = 0;
    while (i < *n && !same_place(&list[i], p))
        i++;
    if (i == *n && *n < max)
        (*n)++;
    if (i >= *n)
        i = *n - 1;
    memmove(list + 1, list, (size_t)i * sizeof(*list));
    list[0] = *p;                       /* the newest first */
}

static void state_save(void)
{
    static char out[(MAX_RECENT + MAX_MADE) * (K86_PATH_MAX + K86_NAME_MAX + 16)];
    size_t n = 0;
    for (int i = 0; i < nrecent + nmade; i++) {
        const struct place *p = i < nrecent ? &recent[i] : &made[i - nrecent];
        n += (size_t)snprintf(out + n, sizeof(out) - n, "%c\t%d\t%s\t%s\n", i < nrecent ? 'R' : 'M', p->vol, p->dir,
                              p->name);
    }
    k86_write(home_vol, home_dir, STATE_FILE, out, (uint32_t)n);
}

static void state_load(void)
{
    static char in[(MAX_RECENT + MAX_MADE) * (K86_PATH_MAX + K86_NAME_MAX + 16)];
    int n = k86_read(home_vol, home_dir, STATE_FILE, in, sizeof(in) - 1);
    if (n <= 0)
        return;
    in[n] = 0;
    for (char *line = in, *end; (end = strchr(line, '\n')); line = end + 1) {
        *end = 0;
        char *vol = strchr(line, '\t'), *dir = vol ? strchr(vol + 1, '\t') : 0, *name = dir ? strchr(dir + 1, '\t') : 0;
        if (!name)
            continue;
        *dir = *name = 0;
        struct place p = { .vol = atoi(vol + 1) };
        snprintf(p.dir, sizeof(p.dir), "%.*s", (int)sizeof(p.dir) - 1, dir + 1);
        snprintf(p.name, sizeof(p.name), "%.*s", (int)sizeof(p.name) - 1, name + 1);
        if (line[0] == 'R' && nrecent < MAX_RECENT)
            recent[nrecent++] = p;
        else if (line[0] == 'M' && nmade < MAX_MADE)
            made[nmade++] = p;
    }
}

static void forget_recent(int i)
{
    memmove(recent + i, recent + i + 1, (size_t)(--nrecent - i) * sizeof(*recent));
    state_save();
}

/* --- files from a PC ------------------------------------------------------------------ */

static void say(const char *text)
{
    snprintf(toast, sizeof(toast), "%s", text);
    toast_until = k86_uptime_ms() + TOAST_MS;
}

/* The phone's disk takes plain ASCII names only (kernel/fat32.c, fat_bad_name), so a name
 * loses its accents; the text inside a file keeps every one. Adds c at to[n]. */
static int plain_char(uint32_t c, char *to, int n)
{
    /* U+00C0 .. U+00FF without their accents; '_' where there's no plain letter */
    static const char latin[] = "AAAAAA_CEEEEIIIIDNOOOOOxOUUUUY__aaaaaa_ceeeeiiiidnooooo_ouuuuy_y";
    const char *two = c == 0x153 ? "oe" : c == 0x152 ? "OE" : c == 0xe6 ? "ae" : c == 0xc6 ? "AE" :
                      c == 0xdf ? "ss" : 0;
    if (two) {
        to[n++] = two[0];
        to[n++] = two[1];
    } else if (c == 0x2018 || c == 0x2019) {
        to[n++] = '\'';
    } else if (c == 0x2013 || c == 0x2014) {
        to[n++] = '-';
    } else if (c >= 0xc0 && c <= 0xff) {
        to[n++] = latin[c - 0xc0];
    } else if (c >= 32 && c < 127) {
        to[n++] = (char)c;
    } else {
        to[n++] = '_';
    }
    return n;
}

/* A Linux file name (UTF-8) as one the phone's disk takes. */
static void tidy_name(const char *from, char *to)
{
    int n = 0, len = (int)strlen(from);
    for (int i = 0; i < len && n < K86_NAME_MAX - 16;) {
        uint32_t cp;
        i += text_utf8_next(from + i, len - i, &cp);
        n = plain_char(cp, to, n);
        if (strchr("\\/:*?\"<>|", to[n - 1]))
            to[n - 1] = '_';
    }
    while (n && (to[n - 1] == ' ' || to[n - 1] == '.'))
        n--;
    int from_start = 0;
    while (to[from_start] == ' ' && from_start < n)
        from_start++;
    memmove(to, to + from_start, (size_t)(n - from_start));
    n -= from_start;
    if (!n)
        to[n++] = '_';
    to[n] = 0;
}

static int ext_is(const char *name, const char *ext);

/* Is any program holding this file open? The USB file transfer (umtprd) writes a
 * file under its real name, and keeps it open until all of it is there. */
static int held_open(const char *path)
{
    char want[PATH_MAX], link[64 + 256], to[PATH_MAX];
    if (!realpath(path, want))
        return 0;
    DIR *proc = opendir("/proc");
    if (!proc)
        return 0;
    int held = 0;
    struct dirent *p, *f;
    while (!held && (p = readdir(proc))) {
        if (p->d_name[0] < '0' || p->d_name[0] > '9')
            continue;
        char fds[64];
        snprintf(fds, sizeof(fds), "/proc/%.20s/fd", p->d_name);
        DIR *d = opendir(fds);
        if (!d)
            continue;
        while (!held && (f = readdir(d))) {
            snprintf(link, sizeof(link), "%s/%.255s", fds, f->d_name);
            ssize_t n = readlink(link, to, sizeof(to) - 1);
            if (n > 0) {
                to[n] = 0;
                held = !strcmp(to, want);
            }
        }
        closedir(d);
    }
    closedir(proc);
    return held;
}

static void import_inbox(void)
{
    const char *inbox = getenv("LKX_DOC_INBOX") ? getenv("LKX_DOC_INBOX") : INBOX;
    DIR *d = opendir(inbox);
    int added = 0, failed = 0, arriving = 0;
    if (!d)
        return;
    char docs[K86_PATH_MAX];
    struct dirent *e;
    while ((e = readdir(d))) {
        char from[1024];
        struct stat st;
        snprintf(from, sizeof(from), "%s/%s", inbox, e->d_name);
        if (e->d_name[0] == '.' || stat(from, &st) || !S_ISREG(st.st_mode))
            continue;
        /* empty: the USB transfer makes the file first, then fills it */
        if (!st.st_size)
            continue;
        if (held_open(from)) {
            arriving++;
            continue;
        }
        size_t n = strlen(e->d_name);
        int a_big_kind = (n > 5 && ext_is(e->d_name + n - 5, "docx")) || (n > 4 && ext_is(e->d_name + n - 4, "pdf"));
        if ((uint64_t)st.st_size > (a_big_kind ? WORD_LIMIT : SIZE_LIMIT) || documents_folder(docs, sizeof(docs))) {
            failed++;
            continue;
        }
        struct place p = { .vol = home_vol };
        snprintf(p.dir, sizeof(p.dir), "%s", docs);
        tidy_name(e->d_name, p.name);
        if (exists(p.vol, p.dir, p.name)) {
            char wanted[K86_NAME_MAX];
            snprintf(wanted, sizeof(wanted), "%s", p.name);
            if (free_copy_name(p.vol, p.dir, wanted, "new", p.name)) {
                failed++;
                continue;
            }
        }
        FILE *f = fopen(from, "rb");
        char *data = malloc((size_t)st.st_size + 1);
        int ok = f && data && fread(data, 1, (size_t)st.st_size, f) == (size_t)st.st_size &&
                 k86_write(p.vol, p.dir, p.name, data, (uint32_t)st.st_size) >= 0;
        if (f)
            fclose(f);
        free(data);
        if (!ok) {
            failed++;
            continue;                   /* it stays in the inbox */
        }
        unlink(from);
        list_add(recent, &nrecent, MAX_RECENT, &p);
        k86_logf("litesuite: from the PC: %s", p.name);
        added++;
    }
    closedir(d);
    if (added)
        state_save();
    if (failed)
        say("Some files from the PC couldn't be added.");
    else if (arriving)
        say("A file from the PC is still copying.");
    else if (added)
        say(added == 1 ? "A new file from the PC is in Documents." : "New files from the PC are in Documents.");
}

/* --- the layout ----------------------------------------------------------------------- */

static int line_h(void)
{
    return text_height(TEXT_BODY) + LINE_GAP;
}

static int advance(uint32_t c)
{
    int byte = text_byte(c);
    return text_advance64(byte < 0 ? TEXT_MISSING[0] : (char)byte, TEXT_BODY);
}

static int text_width_px(void)
{
    return canvas.w - 2 * MARGIN - 8;
}

static int tool_h(void)
{
    if (page == P_PDF)
        return TOOL_H;                          /* the page buttons, always */
    return !editing ? 0 : page == P_WORD || page == P_SHEET ? 2 * TOOL_H - 12 : TOOL_H;
}

static int view_bottom(void)
{
    return canvas.h - tool_h();
}

static int scroll_max(void)
{
    if (page == P_WORD) {
        int m = page_height(doc.layout) + (editing ? 96 : 0) - (view_bottom() - BAR_H);
        return m > 0 ? m : 0;
    }
    if (page != P_DOC)
        return 0;
    /* while editing, the last line can be brought up from the very bottom */
    int m = (int)doc.buf.nlines * line_h() + PAD_TOP + (editing ? line_h() * 2 : 24) - (view_bottom() - BAR_H);
    return m > 0 ? m : 0;
}

static void scroll_to(int y)
{
    int m = scroll_max();
    scroll = y < 0 ? 0 : y > m ? m : y;
    if (scroll == 0 || scroll == m)
        vel = 0;
}

static void show_cursor(void)
{
    if (page == P_WORD) {
        int x, y, h, room = view_bottom() - BAR_H;
        if (!page_cursor(doc.layout, doc.pos.uid, doc.pos.off, &x, &y, &h))
            scroll_to(scroll);
        else if (y - 8 < scroll)
            scroll_to(y - 24);
        else if (y + h + 8 > scroll + room)
            scroll_to(y + h + 24 - room);
        else
            scroll_to(scroll);
        return;
    }
    int lh = line_h(), y = PAD_TOP + (int)buf_line_of(&doc.buf, cursor) * lh, room = view_bottom() - BAR_H;
    if (y - 8 < scroll)
        scroll_to(y - PAD_TOP);
    else if (y + lh + 8 > scroll + room)
        scroll_to(y + lh + 8 - room);
    else
        scroll_to(scroll);
}

/* --- opening and saving --------------------------------------------------------------- */

static const char *ext_of(const char *name)
{
    const char *dot = strrchr(name, '.');
    return dot ? dot + 1 : "";
}

static int ext_is(const char *name, const char *ext)
{
    const char *e = ext_of(name);
    while (*e && *ext && (*e | 32) == *ext)
        e++, ext++;
    return !*e && !*ext;
}

/* Why a kind of file can't be opened yet, or NULL if it may be text. */
static const char *not_yet(const char *name)
{
    if (ext_is(name, "pptx"))
        return "LiteSuite can't open slides yet.";
    if (ext_is(name, "doc") || ext_is(name, "xls") || ext_is(name, "ppt"))
        return "LiteSuite can't open old Office files. Save it as a newer one on a PC.";
    return 0;
}

static void close_doc(void)
{
    if (page == P_DOC)
        buf_free(&doc.buf);
    if (page == P_PDF)
        pdf_close(&pdf);
    dx_edit_free(doc.edit);
    page_free(doc.layout);
    docx_close(doc.word);
    xl_close(doc.book);
    if (page == P_WORD || page == P_SHEET || page == P_PDF)
        page = P_HOME;
    memset(&doc, 0, sizeof(doc));
    editing = keyboard = may_pick = picking = 0;
    cursor = 0;
}

static void go_home(void)
{
    close_doc();
    page = P_HOME;
    scroll = glide = 0;
    import_inbox();
}

static void cant(const char *name, const char *why)
{
    snprintf(cant_name, sizeof(cant_name), "%s", name);
    snprintf(cant_why, sizeof(cant_why), "%s", why);
    page = P_CANT;
    k86_logf("litesuite: can't open %s: %s", name, why);
}

/* Reading and laying out a big document takes a while: a system call now and
 * then tells the watchdog we haven't stopped. */
static void still_here(void)
{
    k86_uptime_ms();
}

static void open_word(const struct place *p)
{
    k86_loading(1);
    draw();
    uint32_t t0 = k86_uptime_ms();
    const char *why = 0;
    struct docx *word = 0;
    struct page_layout *layout = 0;
    uint8_t *bytes = malloc(WORD_LIMIT + 1);
    int n = bytes ? k86_read(p->vol, p->dir, p->name, bytes, WORD_LIMIT + 1) : -ENOMEM;
    if (n == -ENOENT) {
        why = "It isn't there any more.";
        for (int i = 0; i < nrecent; i++)
            if (same_place(&recent[i], p))
                forget_recent(i);
    } else if (n < 0) {
        why = n == -ENOMEM ? "There isn't enough memory." : disk_why(n);
    } else if ((uint32_t)n > WORD_LIMIT) {
        why = "It's too big: LiteSuite opens Word documents up to 30 MB.";
    } else {
        uint8_t *fits = realloc(bytes, (size_t)n + 1);
        word = docx_open(fits ? fits : bytes, (size_t)n, &why);     /* the bytes are its now */
        bytes = 0;
        if (word && !(layout = page_make(word, canvas.w, still_here)))
            why = "There isn't enough memory.";
    }
    free(bytes);
    k86_loading(0);
    if (!layout) {
        docx_close(word);
        cant(p->name, why);
        return;
    }
    doc.at = *p;
    doc.word = word;
    doc.layout = layout;
    page = P_WORD;
    list_add(recent, &nrecent, MAX_RECENT, p);
    state_save();
    k86_logf("litesuite: open %s (%d bytes, %d blocks, %d px, %u ms)", p->name, n, word->nblocks, page_height(layout),
             (unsigned)(k86_uptime_ms() - t0));
}

/* The spreadsheet's place on the screen, and whether it's being changed. */
static void grid_follow(void)
{
    grid.area = (struct gfx_rect){ 0, BAR_H, canvas.w, view_bottom() - BAR_H };
    grid.editing = editing;
    grid.keyboard = editing && keyboard;
}

/* What the spreadsheet had to say, and the keyboard it asked for. */
static void grid_after(void)
{
    if (editing)
        keyboard = grid.keyboard;
    if (grid.message) {
        say(grid.message);
        grid.message = 0;
    }
}

static void show_book(struct xl_book *b)
{
    doc.book = b;
    page = P_SHEET;
    sheet_ui_init(&grid, b);
    scroll = glide = 0;
}

static void open_sheet(const struct place *p)
{
    k86_loading(1);
    draw();
    uint32_t t0 = k86_uptime_ms();
    const char *why = 0;
    struct xl_book *book = 0;
    uint8_t *bytes = malloc(SIZE_LIMIT + 1);
    int n = bytes ? k86_read(p->vol, p->dir, p->name, bytes, SIZE_LIMIT + 1) : -ENOMEM;
    if (n == -ENOENT) {
        why = "It isn't there any more.";
        for (int i = 0; i < nrecent; i++)
            if (same_place(&recent[i], p))
                forget_recent(i);
    } else if (n < 0) {
        why = n == -ENOMEM ? "There isn't enough memory." : disk_why(n);
    } else if ((uint32_t)n > SIZE_LIMIT) {
        why = "It's too big: LiteSuite opens spreadsheets up to 10 MB.";
    } else {
        uint8_t *fits = realloc(bytes, (size_t)n + 1);
        book = xl_open(fits ? fits : bytes, (size_t)n, &why, still_here);       /* the bytes are its now */
        bytes = 0;
    }
    free(bytes);
    k86_loading(0);
    if (!book) {
        cant(p->name, why);
        return;
    }
    doc.at = *p;
    show_book(book);
    list_add(recent, &nrecent, MAX_RECENT, p);
    state_save();
    if (book->sheet[grid.sheet].has_drawing)
        say("Charts and pictures on this sheet aren't shown.");
    k86_logf("litesuite: open %s (%d bytes, %d sheets, %d cells, %u ms)", p->name, n, book->nsheet, book->cells,
             (unsigned)(k86_uptime_ms() - t0));
}

static void open_pdf(const struct place *p)
{
    if (!pdf_available()) {
        cant(p->name, "Reading PDFs isn't set up on this phone.");
        return;
    }
    k86_loading(1);
    draw();
    const char *why = 0;
    uint8_t *bytes = malloc(WORD_LIMIT + 1);
    int n = bytes ? k86_read(p->vol, p->dir, p->name, bytes, WORD_LIMIT + 1) : -ENOMEM;
    if (n == -ENOENT) {
        why = "It isn't there any more.";
        for (int i = 0; i < nrecent; i++)
            if (same_place(&recent[i], p))
                forget_recent(i);
    } else if (n < 0) {
        why = n == -ENOMEM ? "There isn't enough memory." : disk_why(n);
    } else if ((uint32_t)n > WORD_LIMIT) {
        why = "It's too big: LiteSuite opens PDFs up to 30 MB.";
    } else if (n < 5 || memcmp(bytes, "%PDF-", 5)) {
        why = "This isn't a PDF.";
    } else {
        pdf_open(&pdf, bytes, (size_t)n, canvas.w, k86_uptime_ms(), &why);
    }
    free(bytes);
    k86_loading(0);
    if (why) {
        cant(p->name, why);
        return;
    }
    doc.at = *p;
    page = P_PDF;
    k86_logf("litesuite: reading %s (%d bytes)", p->name, n);
}

/* What the PDF tool has done since last time. 1 if the screen should be drawn again. */
static int pdf_follow(void)
{
    if (page != P_PDF)
        return 0;
    const char *why = 0;
    switch (pdf_tick(&pdf, k86_uptime_ms(), &why)) {
    case PDF_COUNTED:
        list_add(recent, &nrecent, MAX_RECENT, &doc.at);
        state_save();
        k86_logf("litesuite: open %s (%d pages)", doc.at.name, pdf.pages);
        return 1;
    case PDF_PAGE:
        k86_logf("litesuite: page %d of %d (%d x %d, %u ms)", pdf.shown_page, pdf.pages, pdf.w, pdf.h,
                 (unsigned)(k86_uptime_ms() - pdf.started));
        return 1;
    case PDF_PAGE_FAILED:
        k86_logf("litesuite: page %d couldn't be drawn", pdf.page);
        say("That page couldn't be shown.");
        return 1;
    case PDF_CANT: {
        char name[K86_NAME_MAX];
        snprintf(name, sizeof(name), "%s", doc.at.name);
        int from_files = doc.from_files;
        close_doc();
        doc.from_files = from_files;
        cant(name, why);
        return 1;
    }
    default:
        return 0;
    }
}

/* The loading ring turns while a page is being drawn. */
static void ring_follow(void)
{
    int want = page == P_PDF && pdf_busy(&pdf);
    if (want != ring) {
        ring = want;
        k86_loading(want);
    }
}

static void new_sheet(void)
{
    close_doc();
    page = P_HOME;
    size_t len = 0;
    uint8_t *bytes = xl_blank(&len);
    const char *why = 0;
    struct xl_book *book = bytes ? xl_open(bytes, len, &why, 0) : 0;    /* the bytes are its now */
    if (!book) {
        say("There isn't enough memory.");
        return;
    }
    show_book(book);
    doc.untitled = 1;
    doc.at.vol = home_vol;
    snprintf(doc.at.name, sizeof(doc.at.name), "Untitled.xlsx");
    editing = keyboard = 1;
    k86_log("litesuite: new spreadsheet");
}

static void open_place(const struct place *at, int from_files)
{
    struct place p = *at;               /* it may be in the recent list, which changes */
    close_doc();
    page = P_HOME;
    scroll = glide = 0;
    doc.from_files = from_files;
    const char *why = not_yet(p.name);
    if (why) {
        cant(p.name, why);
        return;
    }
    if (ext_is(p.name, "docx")) {
        open_word(&p);
        return;
    }
    if (ext_is(p.name, "xlsx")) {
        open_sheet(&p);
        return;
    }
    if (ext_is(p.name, "pdf")) {
        open_pdf(&p);
        return;
    }
    k86_loading(1);
    draw();
    uint32_t t0 = k86_uptime_ms(), *text = 0;
    size_t count = 0;
    uint8_t *bytes = malloc(SIZE_LIMIT + 1);
    int n = bytes ? k86_read(p.vol, p.dir, p.name, bytes, SIZE_LIMIT + 1) : -ENOMEM;
    struct doc_format format = { 0, 0 };
    if (n == -ENOENT) {
        why = "It isn't there any more.";
        for (int i = 0; i < nrecent; i++)
            if (same_place(&recent[i], &p))
                forget_recent(i);
    } else if (n < 0) {
        why = n == -ENOMEM ? "There isn't enough memory." : disk_why(n);
    } else if ((uint32_t)n > SIZE_LIMIT) {
        why = "It's too big: LiteSuite opens files up to 10 MB.";
    } else {
        int err = doc_decode(bytes, (size_t)n, &text, &count, &format);
        if (err)
            why = err == DOC_NOT_TEXT ? "This isn't a text file." : "There isn't enough memory.";
    }
    free(bytes);
    if (!why && buf_init(&doc.buf, text, count, text_width_px(), advance))
        why = "There isn't enough memory.";
    free(text);
    k86_loading(0);
    if (why) {
        cant(p.name, why);
        return;
    }
    doc.at = p;
    doc.format = format;
    page = P_DOC;
    list_add(recent, &nrecent, MAX_RECENT, &p);
    state_save();
    k86_logf("litesuite: open %s (%d bytes, %u lines, %u ms)%s", p.name, n, (unsigned)doc.buf.nlines,
             (unsigned)(k86_uptime_ms() - t0), format.crlf ? " crlf" : "");
}

static void new_doc(void)
{
    close_doc();
    if (buf_init(&doc.buf, 0, 0, text_width_px(), advance)) {
        say("There isn't enough memory.");
        return;
    }
    page = P_DOC;
    doc.untitled = 1;
    doc.format = (struct doc_format){ DOC_UTF8, 0 };
    doc.at.vol = home_vol;
    snprintf(doc.at.name, sizeof(doc.at.name), "Untitled.txt");
    editing = keyboard = 1;
    scroll = glide = 0;
    k86_log("litesuite: new file");
}

/* --- editing a Word document ----------------------------------------------------------- */

static void sel_range(int *from, int *to)
{
    int a = doc.anchor >= 0 ? doc.anchor : doc.pos.off;
    *from = a < doc.pos.off ? a : doc.pos.off;
    *to = a < doc.pos.off ? doc.pos.off : a;
}

/* The page again, whole: after a change that couldn't be laid out bit by bit. */
static void lay_again(void)
{
    struct page_layout *again = page_make(doc.word, canvas.w, still_here);
    if (again) {
        page_free(doc.layout);
        doc.layout = again;
    }
}

/* What every change to a Word document ends with: err and where it left things. */
static void changed(int err, struct dx_pos at, struct dx_change ch)
{
    if (err) {
        say(err == DX_MEMORY ? "There isn't enough memory." : "That can't be done here.");
        return;
    }
    if (page_update(doc.layout, ch.first, ch.old, ch.now))
        lay_again();
    doc.pos = at;
    doc.anchor = -1;
    want_x = -1;
    toast[0] = 0;
    show_cursor();
}

static void word_to_place(struct dx_pos to)
{
    doc.pos = to;
    doc.anchor = -1;
    want_x = -1;
    dx_moved(doc.edit);
    show_cursor();
}

/* What's picked becomes ins; with nothing to put in or picked, way < 0 is
 * Backspace and way > 0 Delete. */
static void word_replace(const uint32_t *ins, int nins, int way)
{
    int from, to;
    sel_range(&from, &to);
    struct dx_pos at = doc.pos;
    struct dx_change ch = { -1, 0, 0 };
    if (!nins && from == to) {
        if (way < 0 && from == 0) {
            int err = dx_join(doc.edit, doc.pos.uid, &at, &ch);
            changed(err, at, ch);
            return;
        }
        if (way > 0 && to == dx_length(doc.word, doc.pos.uid)) {
            int err = dx_join_next(doc.edit, doc.pos.uid, &at, &ch);
            changed(err, at, ch);
            return;
        }
        if (way < 0)
            from--;
        else
            to++;
    }
    int err = dx_replace(doc.edit, doc.pos.uid, from, to, ins, nins, &at, &ch);
    changed(err, at, ch);
}

static void word_enter(void)
{
    int from, to;
    sel_range(&from, &to);
    struct dx_pos at = doc.pos;
    struct dx_change ch = { -1, 0, 0 };
    int err = dx_enter(doc.edit, doc.pos.uid, from, to, &at, &ch);
    changed(err, at, ch);
}

/* The tools: Bold, Italic, Underline; Style and List go to the next kind at each tap. */
static void word_format(int id)
{
    int from, to;
    sel_range(&from, &to);
    struct dx_pos at = doc.pos;
    struct dx_change ch = { -1, 0, 0 };
    if (id == B_STYLE || id == B_LIST) {
        const struct dx_block *b = dx_find(doc.word, doc.pos.uid);
        if (!b)
            return;
        int err = id == B_STYLE ? dx_heading(doc.edit, doc.pos.uid, b->style > 1 ? 0 : b->style + 1, &at, &ch)
                                : dx_list(doc.edit, doc.pos.uid, (dx_list_of(doc.word, doc.pos.uid) + 1) % 3, &at, &ch);
        changed(err, at, ch);
        return;
    }
    int flag = id == B_BOLD ? RUN_BOLD : id == B_ITALIC ? RUN_ITALIC : RUN_UNDERLINE;
    struct dx_pos was = doc.pos;
    int anchor = doc.anchor;
    int err = dx_toggle(doc.edit, doc.pos.uid, from, to, flag, &at, &ch);
    if (err) {
        changed(err, at, ch);
        return;
    }
    if (page_update(doc.layout, ch.first, ch.old, ch.now))
        lay_again();
    doc.pos = was;                              /* what was picked stays picked */
    doc.anchor = anchor;
    show_cursor();
}

static void word_history(int redo)
{
    struct dx_pos at = doc.pos;
    struct dx_change ch = { -1, 0, 0 };
    int err = redo ? dx_redo(doc.edit, &at, &ch) : dx_undo(doc.edit, &at, &ch);
    if (err != DX_NO)
        changed(err, at, ch);
}

/* The next line up or down that may be changed, near x. 1 if there's one. */
static int word_line(struct dx_pos from, int way, int x, struct dx_pos *to)
{
    for (int i = 0; i < 40; i++) {
        if (!page_vertical(doc.layout, from, way, x, to))
            return 0;
        if (dx_can_edit(doc.edit, to->uid))
            return 1;
        from = *to;
    }
    return 0;
}

static void word_arrow(int way)
{
    struct dx_pos to = doc.pos;
    if (way < 0 ? doc.pos.off > 0 : doc.pos.off < dx_length(doc.word, doc.pos.uid))
        to.off += way;
    else if (!word_line(doc.pos, way, way < 0 ? 100000 : 0, &to))
        return;
    word_to_place(to);
}

static void word_up_down(int way)
{
    int x, y, h;
    if (want_x < 0 && page_cursor(doc.layout, doc.pos.uid, doc.pos.off, &x, &y, &h))
        want_x = x;
    int keep = want_x;
    struct dx_pos to;
    if (word_line(doc.pos, way, keep, &to))
        word_to_place(to);
    want_x = keep;
}

/* A tap on the page while editing. */
static void word_tap(int x, int y)
{
    struct dx_pos to;
    if (!page_hit(doc.layout, x, y - BAR_H + scroll, &to))
        return;
    if (!dx_can_edit(doc.edit, to.uid)) {
        say("LiteSuite can't change this part.");
        return;
    }
    word_to_place(to);
    keyboard = 1;
}

static int letter_at(int uid, int i)
{
    uint32_t c = i >= 0 ? dx_char(doc.word, uid, i) : 0;
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= 0xc0 && c < 0x2000);
}

/* The finger has been held still: pick the word under it. 1 if there is one. */
static int word_pick(void)
{
    struct dx_pos to;
    if (!page_hit(doc.layout, press_x, press_y - BAR_H + scroll, &to) || !dx_can_edit(doc.edit, to.uid))
        return 0;
    int from = to.off, end = to.off;
    while (letter_at(to.uid, from - 1))
        from--;
    while (letter_at(to.uid, end))
        end++;
    if (from == end)
        return 0;
    word_to_place((struct dx_pos){ to.uid, end });
    doc.anchor = pick_from = from;
    pick_to = end;
    k86_log("litesuite: picked a word");
    return 1;
}

/* ... and dragged: the selection follows, from that word. */
static void word_pick_more(int x, int y)
{
    struct dx_pos to;
    if (!page_hit(doc.layout, x, y - BAR_H + scroll, &to) || to.uid != doc.pos.uid)
        return;
    if (to.off < pick_from) {
        doc.anchor = pick_to;
        doc.pos.off = to.off;
    } else {
        doc.anchor = pick_from;
        doc.pos.off = to.off > pick_to ? to.off : pick_to;
    }
}

/* Edit: the cursor goes where you're reading. */
static void word_edit(void)
{
    if (doc.word->cut) {
        say("This document is too long to change.");
        return;
    }
    if (!doc.edit && !(doc.edit = dx_edit_new(doc.word))) {
        say("There isn't enough memory.");
        return;
    }
    struct dx_pos to = { 0, 0 };
    for (int y = scroll + 24; y < scroll + canvas.h / 2 && !to.uid; y += 20) {
        struct dx_pos hit;
        if (page_hit(doc.layout, canvas.w - 40, y, &hit) && dx_can_edit(doc.edit, hit.uid))
            to = hit;
    }
    if (!to.uid)
        to = (struct dx_pos){ dx_first_editable(doc.edit, 0), 0 };
    if (!to.uid) {
        say("There's nothing here LiteSuite can change.");
        return;
    }
    editing = keyboard = 1;
    doc.pos = to;
    doc.anchor = -1;
    want_x = -1;
    k86_log("litesuite: editing");
}

static void new_word(void)
{
    close_doc();
    page = P_HOME;
    size_t len = 0;
    uint8_t *bytes = dx_blank(&len);
    const char *why = 0;
    struct docx *word = bytes ? docx_open(bytes, len, &why) : 0;       /* the bytes are its now */
    struct page_layout *layout = word ? page_make(word, canvas.w, 0) : 0;
    if (!layout) {
        docx_close(word);
        say("There isn't enough memory.");
        return;
    }
    doc.word = word;
    doc.layout = layout;
    page = P_WORD;
    doc.untitled = 1;
    doc.at.vol = home_vol;
    snprintf(doc.at.name, sizeof(doc.at.name), "Untitled.docx");
    scroll = glide = 0;
    k86_log("litesuite: new document");
    word_edit();
}

static int unsaved(void)
{
    if (page == P_SHEET)
        return sheet_ui_dirty(&grid);
    return page == P_DOC ? buf_dirty(&doc.buf) : page == P_WORD && doc.edit && dx_dirty(doc.edit);
}

static void saved_now(void)
{
    if (page == P_DOC) {
        buf_saved(&doc.buf);
    } else if (page == P_SHEET) {
        sheet_ui_cancel(&grid);                 /* what was thrown away, typed and all */
        xl_saved(doc.book);
    } else if (doc.edit) {
        dx_saved(doc.edit);
    }
}

/* What's half typed goes in first. 0 if it can't: then nothing else should happen. */
static int typed_in(void)
{
    if (page != P_SHEET || sheet_ui_commit(&grid))
        return 1;
    grid_after();
    return 0;
}

#define NOT_TRUSTED (-1000)             /* the file we made didn't read back the same */

/* The Word document to a place. 0, the disk's error, or NOT_TRUSTED. */
static int write_word(const struct place *p)
{
    k86_loading(1);
    draw();
    size_t len = 0;
    uint8_t *bytes = doc.edit ? dx_save(doc.edit, &len) : 0;
    int err = !bytes ? NOT_TRUSTED : len > WORD_LIMIT ? -ENOSPC : k86_write(p->vol, p->dir, p->name, bytes, (uint32_t)len);
    free(bytes);
    k86_loading(0);
    return err < 0 ? err : 0;
}

/* ... and the spreadsheet. */
static int write_book(const struct place *p)
{
    k86_loading(1);
    draw();
    size_t len = 0;
    uint8_t *bytes = xl_save(doc.book, &len, still_here);
    int err = !bytes ? NOT_TRUSTED : len > SIZE_LIMIT ? -ENOSPC : k86_write(p->vol, p->dir, p->name, bytes, (uint32_t)len);
    free(bytes);
    k86_loading(0);
    return err < 0 ? err : 0;
}

static const char *save_why(int err)
{
    return err == NOT_TRUSTED ? "LiteSuite couldn't make a safe copy of this." : disk_why(err);
}

/* The text to a place. 0 or the disk's error. */
static int write_to(const struct place *p, struct doc_format *format)
{
    if (page == P_WORD)
        return write_word(p);
    if (page == P_SHEET)
        return write_book(p);
    size_t len = 0;
    uint8_t *bytes = doc_encode(buf_text(&doc.buf), doc.buf.len, format, &len);
    int err = !bytes ? -ENOMEM : len > 32u * 1024 * 1024 ? -ENOSPC : k86_write(p->vol, p->dir, p->name, bytes,
                                                                                (uint32_t)len);
    free(bytes);
    return err < 0 ? err : 0;
}

/* Is this a file we may write over? Ones we made, and copies. */
static int ours(const struct place *p)
{
    for (int i = 0; i < nmade; i++)
        if (same_place(&made[i], p))
            return 1;
    return strstr(p->name, " (edited") != 0;
}

static void ask_name(const char *name, const char *wrong)
{
    wg_dialog_init(&dialog, "Save as", wrong ? wrong : "It will be in Documents.", "Save", WG_BUTTON_SUGGESTED, 1);
    if (wrong)
        wg_dialog_set_body(&dialog, wrong, 1);
    wg_entry_set(&dialog.entry, name);
    dialog.entry.focused = 1;
    naming = 1;
}

/* What was waiting for the save (or for the changes to be thrown away). */
static void carry_on(void)
{
    enum after a = after;
    after = AFTER_NOTHING;
    if (a == AFTER_VIEW) {
        editing = keyboard = 0;
        scroll_to(scroll);
    } else if (a == AFTER_OPEN) {
        struct place p = { .vol = next_open.volume };
        snprintf(p.dir, sizeof(p.dir), "%s", next_open.dir);
        snprintf(p.name, sizeof(p.name), "%s", next_open.name);
        open_place(&p, 1);
    }
}

/* 1 when it's on the disk; 0 if it failed, or a name is being asked for first. */
static int save(void)
{
    if (!typed_in()) {
        after = AFTER_NOTHING;
        return 0;
    }
    if (doc.untitled) {
        ask_name("", 0);
        return 0;
    }
    struct place to = doc.at;
    int copy = !ours(&doc.at);
    int err = copy ? free_copy_name(to.vol, to.dir, doc.at.name, "edited", to.name) : 0;
    struct doc_format format = doc.format;
    if (!err)
        err = write_to(&to, &format);
    if (err) {
        say(err == -ENOMEM ? "Not saved: there isn't enough memory." : save_why(err));
        k86_logf("litesuite: save failed (%d)", err);
        after = AFTER_NOTHING;
        return 0;
    }
    int new_encoding = format.encoding != doc.format.encoding;
    doc.format = format;
    doc.at = to;
    saved_now();
    list_add(made, &nmade, MAX_MADE, &to);
    list_add(recent, &nrecent, MAX_RECENT, &to);
    state_save();
    char text[160];
    snprintf(text, sizeof(text), copy ? "Saved as a copy: %s" : new_encoding ? "Saved (now as UTF-8)" : "Saved", to.name);
    say(text);
    k86_logf("litesuite: saved %s%s", to.name, copy ? " (a copy)" : "");
    return 1;
}

static void save_as_named(void)
{
    char name[K86_NAME_MAX], docs[K86_PATH_MAX], typed[WG_TEXT_MAX];
    snprintf(typed, sizeof(typed), "%s", dialog.entry.text);    /* asking again clears the box */
    int n = 0;
    for (int i = 0; typed[i] && n < K86_NAME_MAX - 6; i++)
        n = plain_char(text_codepoint((uint8_t)typed[i]), name, n);
    int first = 0;
    while (first < n && name[first] == ' ')
        first++;
    memmove(name, name + first, (size_t)(n - first));
    n -= first;
    while (n && (name[n - 1] == ' ' || name[n - 1] == '.'))
        n--;
    name[n] = 0;
    if (strpbrk(name, "\\/:*?\"<>|")) {
        ask_name(typed, "A name can't have that character.");
        return;
    }
    if (!n || name[0] == '.') {
        ask_name(typed, "Give it a name.");
        return;
    }
    if (page == P_WORD || page == P_SHEET) {
        const char *ends = page == P_WORD ? ".docx" : ".xlsx";
        if (!(strlen(name) > 5 && !strcmp(name + strlen(name) - 5, ends)))
            strcat(name, ends);
    } else if (!strchr(name, '.')) {
        strcat(name, ".txt");
    }
    int err = documents_folder(docs, sizeof(docs));
    if (!err && exists(home_vol, docs, name)) {
        ask_name(typed, "There's a file with that name already.");
        return;
    }
    struct place to = { .vol = home_vol };
    snprintf(to.dir, sizeof(to.dir), "%s", docs);
    snprintf(to.name, sizeof(to.name), "%s", name);
    if (!err)
        err = write_to(&to, &doc.format);
    if (err) {
        ask_name(typed, save_why(err));
        return;
    }
    naming = 0;
    doc.untitled = 0;
    doc.at = to;
    saved_now();
    list_add(made, &nmade, MAX_MADE, &to);
    list_add(recent, &nrecent, MAX_RECENT, &to);
    state_save();
    say("Saved in Documents");
    k86_logf("litesuite: saved %s (new)", name);
    carry_on();
}

/* The app is being closed with changes: keep them, beside the file, without touching it. */
static void rescue(void)
{
    if (!unsaved() || (page == P_DOC && !doc.buf.len))
        return;
    if (page == P_SHEET && !sheet_ui_commit(&grid))
        sheet_ui_cancel(&grid);                 /* half a formula can't be kept */
    if (!unsaved())
        return;
    struct place to = doc.at;
    if (doc.untitled && documents_folder(to.dir, sizeof(to.dir)))
        return;
    if (free_copy_name(to.vol, to.dir, doc.at.name, "unsaved", to.name))
        return;
    struct doc_format format = doc.format;
    if (write_to(&to, &format))
        return;
    list_add(made, &nmade, MAX_MADE, &to);
    list_add(recent, &nrecent, MAX_RECENT, &to);
    state_save();
    k86_logf("litesuite: kept unsaved changes as %s", to.name);
}

/* --- buttons -------------------------------------------------------------------------- */

static int inside(struct gfx_rect r, int x, int y)
{
    return r.w && x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

static const char *action_label(void)
{
    return editing ? "Save" : "Edit";
}

/* Where a button is now; empty if it isn't showing. */
static struct gfx_rect button_rect(int id)
{
    struct gfx_rect none = { 0, 0, 0, 0 };
    if (id == B_BACK && page != P_HOME)
        return (struct gfx_rect){ MARGIN - 12, (BAR_H - BAR_D) / 2, BAR_D, BAR_D };
    if (id == B_ACTION && (page == P_DOC || page == P_WORD || page == P_SHEET)) {
        int w = text_width(action_label(), TEXT_BOLD) + 64;
        return (struct gfx_rect){ canvas.w - MARGIN + 12 - w, (BAR_H - BAR_D) / 2, w, BAR_D };
    }
    if (page == P_PDF && id >= B_PREV && id <= B_ZOOM) {
        /* Prev and Next either side of "2 / 5", then Zoom */
        int w = 150, y = canvas.h - TOOL_H + 12;
        int x = id == B_PREV ? MARGIN : id == B_NEXT ? canvas.w - MARGIN - 2 * w - 16 : canvas.w - MARGIN - w;
        return (struct gfx_rect){ x, y, w, TOOL_H - 24 };
    }
    if (page == P_HOME && id >= B_NEWDOC && id <= B_FILES) {
        /* two rows of two: Document, Spreadsheet; Text file, Open from Files */
        int w = (canvas.w - 2 * MARGIN - 16) / 2, k = id - B_NEWDOC;
        return (struct gfx_rect){ MARGIN + (k % 2) * (w + 16), BAR_H + 16 + (k / 2) * (T()->row_h + 20), w, T()->row_h };
    }
    if (page == P_HOME && id >= B_ROW && id < B_ROW + nrecent) {
        struct gfx_rect r = { 0, BAR_H + 2 * T()->row_h + 124 + (id - B_ROW) * ROW_H, canvas.w, ROW_H };
        return r.y + r.h <= canvas.h ? r : none;
    }
    if (page == P_SHEET && editing && id >= B_KEY && id < B_KEY + KEYS) {
        int w = (canvas.w - 2 * MARGIN - (KEYS - 1) * 8) / KEYS, k = id - B_KEY;
        int wider = k == KEYS - 1 ? canvas.w - 2 * MARGIN - (KEYS - 1) * (w + 8) : w;
        return (struct gfx_rect){ MARGIN + k * (w + 8), view_bottom() + 12, wider, TOOL_H - 24 };
    }
    if ((page == P_DOC || page == P_WORD || page == P_SHEET) && editing && id >= B_UNDO && id <= B_RIGHT) {
        int w = (canvas.w - 2 * MARGIN - 3 * 12) / 4;
        return (struct gfx_rect){ MARGIN + (id - B_UNDO) * (w + 12), canvas.h - TOOL_H + 12, w, TOOL_H - 24 };
    }
    if (page == P_WORD && editing && id >= B_BOLD && id <= B_LIST) {
        /* B I U small; Style and List with room for their words */
        int small = 88, wide = (canvas.w - 2 * MARGIN - 4 * 12 - 3 * small) / 2;
        int k = id - B_BOLD, x = MARGIN + (k < 3 ? k * (small + 12) : 3 * (small + 12) + (k - 3) * (wide + 12));
        return (struct gfx_rect){ x, view_bottom() + 12, k < 3 ? small : wide, TOOL_H - 24 };
    }
    return none;
}

static int button_at(int x, int y)
{
    for (int id = B_BACK; id < B_ROW + MAX_RECENT; id++)
        if (inside(button_rect(id), x, y))
            return id;
    return B_NONE;
}

/* The sheet asking what to do with changes: Save, Discard, Cancel. */
static struct gfx_rect sheet_rect(void)
{
    int h = 28 + text_height(TEXT_BOLD) + 16 + 3 * T()->row_h + 24;
    return (struct gfx_rect){ 0, canvas.h - h, canvas.w, h };
}

static struct gfx_rect sheet_item(int k)
{
    struct gfx_rect r = sheet_rect();
    return (struct gfx_rect){ MARGIN, r.y + 28 + text_height(TEXT_BOLD) + 16 + k * T()->row_h, canvas.w - 2 * MARGIN,
                              T()->row_h };
}

/* --- drawing -------------------------------------------------------------------------- */

/* Centred, wrapped at spaces. */
static void paragraph(int y, const char *text, uint32_t colour)
{
    int room = canvas.w - 4 * MARGIN;
    while (*text) {
        int n = 0, cut = 0;
        while (text[n] && text_width_n(text, n + 1, TEXT_BODY) <= room) {
            n++;
            if (!text[n] || text[n] == ' ')
                cut = n;
        }
        if (!cut)
            cut = n ? n : 1;
        text_draw_n(&canvas, (canvas.w - text_width_n(text, cut, TEXT_BODY)) / 2, y, text, cut, TEXT_BODY, colour);
        text += cut;
        while (*text == ' ')
            text++;
        y += line_h();
    }
}

static void chevron(struct gfx_rect b, int way, uint32_t colour)
{
    int cx = b.x + b.w / 2, cy = b.y + b.h / 2;
    gfx_thick_line(&canvas, cx - 6 * way, cy - 12, cx + 6 * way, cy, 5, colour);
    gfx_thick_line(&canvas, cx + 6 * way, cy, cx - 6 * way, cy + 12, 5, colour);
}

static void pill(int id, const char *label, uint32_t bg, uint32_t fg)
{
    struct gfx_rect b = button_rect(id);
    if (!b.w)
        return;
    gfx_fill_round_rect(&canvas, b.x, b.y, b.w, b.h, b.h / 2, held == id ? gfx_mix(bg, fg, 220) : bg);
    if (label)
        text_draw(&canvas, b.x + (b.w - text_width(label, TEXT_BOLD)) / 2, b.y + (b.h - text_height(TEXT_BOLD)) / 2,
                  label, TEXT_BOLD, fg);
}

static void bar_draw(void)
{
    const struct theme *t = T();
    char title[K86_NAME_MAX + 8];
    gfx_fill_rect(&canvas, 0, 0, canvas.w, BAR_H, t->window_bg);
    int x = MARGIN, right = canvas.w - MARGIN;
    if (page != P_HOME) {
        struct gfx_rect b = button_rect(B_BACK);
        pill(B_BACK, 0, t->button_bg, t->fg);
        chevron(b, -1, t->fg);
        x = b.x + b.w + 20;
    }
    if (page == P_DOC || page == P_WORD || page == P_SHEET) {
        int dirty = unsaved(), on = !editing || dirty || doc.untitled;
        pill(B_ACTION, action_label(), editing && on ? t->accent_bg : t->button_bg,
             editing && on ? t->accent_fg : on ? t->fg : t->fg_dim);
        right = button_rect(B_ACTION).x - 16;
        snprintf(title, sizeof(title), "%s%s", dirty ? TEXT_BULLET " " : "", doc.at.name);
    } else {
        snprintf(title, sizeof(title), "%s", page == P_CANT ? cant_name : page == P_PDF ? doc.at.name : "LiteSuite");
    }
    enum text_style st = page == P_HOME || text_width(title, TEXT_HEADING) <= right - x ? TEXT_HEADING : TEXT_BOLD;
    text_draw_fit(&canvas, x, (BAR_H - text_height(st)) / 2, title, right - x, st, t->fg);
    if (page == P_DOC || page == P_WORD || page == P_SHEET || page == P_PDF)
        gfx_fill_rect(&canvas, 0, BAR_H - 1, canvas.w, 1, t->border);
}

static void home_draw(void)
{
    const struct theme *t = T();
    pill(B_NEWDOC, "New document", t->accent_bg, t->accent_fg);
    pill(B_NEWSHEET, "New spreadsheet", t->accent_bg, t->accent_fg);
    pill(B_NEW, "New text file", t->button_bg, t->fg);
    pill(B_FILES, "Open from Files", t->button_bg, t->fg);
    int y = BAR_H + 2 * t->row_h + 72;
    if (!nrecent) {
        paragraph(y + 60, "Files you open show up here. You can also tap a document in Files.", t->fg_dim);
        return;
    }
    text_draw(&canvas, MARGIN, y, "Recent", TEXT_BOLD, t->fg_dim);
    for (int i = 0; i < nrecent; i++) {
        struct gfx_rect r = button_rect(B_ROW + i);
        if (!r.w)
            break;
        if (held == B_ROW + i)
            gfx_fill_rect(&canvas, r.x, r.y, r.w, r.h, t->button_bg);
        char kind[5] = { 0 };
        for (int k = 0; k < 4 && ext_of(recent[i].name)[k]; k++) {
            char c = ext_of(recent[i].name)[k];
            kind[k] = c >= 'a' && c <= 'z' ? (char)(c - 32) : c;
        }
        gfx_fill_round_rect(&canvas, MARGIN, r.y + 16, 72, 72, 14, t->button_bg);
        text_draw(&canvas, MARGIN + 36 - text_width(kind, TEXT_SMALL) / 2, r.y + 52 - text_height(TEXT_SMALL) / 2, kind,
                  TEXT_SMALL, t->accent);
        int tx = MARGIN + 96;
        text_draw_fit(&canvas, tx, r.y + 18, recent[i].name, canvas.w - tx - MARGIN, TEXT_BOLD, t->fg);
        text_draw_fit(&canvas, tx, r.y + 18 + text_height(TEXT_BOLD), recent[i].dir, canvas.w - tx - MARGIN, TEXT_SMALL,
                      t->fg_dim);
    }
}

/* One screen line of the document. Drawn in runs, so tabs and unseen characters can be stepped over. */
static void line_draw(size_t l, int y, uint32_t colour)
{
    size_t i = doc.buf.line[l], end = l + 1 < doc.buf.nlines ? doc.buf.line[l + 1] : doc.buf.len;
    char run[128];
    int n = 0, pen = MARGIN * 64, run_x = pen;
    for (; i < end && pen < canvas.w * 64; i++) {
        uint32_t c = buf_at(&doc.buf, i);
        int hidden = c == '\n' || c == '\r', tab = c == '\t';
        if (n && (tab || hidden || n == (int)sizeof(run))) {
            text_draw_n(&canvas, (run_x + 32) >> 6, y, run, n, TEXT_BODY, colour);
            n = 0;
        }
        if (hidden)
            continue;
        if (tab) {
            pen += 4 * advance(' ');
            continue;
        }
        if (!n)
            run_x = pen;
        int byte = text_byte(c);
        run[n++] = byte < 0 ? TEXT_MISSING[0] : (char)byte;
        pen += advance(c);
    }
    if (n)
        text_draw_n(&canvas, (run_x + 32) >> 6, y, run, n, TEXT_BODY, colour);
}

/* A bar at the right showing where we are in a long document. */
static void thumb_draw(int bottom, int total, uint32_t colour)
{
    int room = bottom - BAR_H, m = scroll_max();
    if (m <= 0)
        return;
    int thumb = (int)((long)room * room / (total > room ? total : room + 1));
    if (thumb < 40)
        thumb = 40;
    gfx_fill_round_rect(&canvas, canvas.w - 10, BAR_H + (int)((long)(room - thumb) * scroll / m), 5, thumb, 2, colour);
}

/* The editor's tools along the bottom: Undo, Redo and the arrows. */
static void tools_draw(int can_undo, int can_redo)
{
    const struct theme *t = T();
    int y = view_bottom();
    gfx_fill_rect(&canvas, 0, y, canvas.w, tool_h(), t->headerbar_bg);
    gfx_fill_rect(&canvas, 0, y, canvas.w, 1, t->headerbar_border);
    pill(B_UNDO, "Undo", t->button_bg, can_undo ? t->fg : t->fg_dim);
    pill(B_REDO, "Redo", t->button_bg, can_redo ? t->fg : t->fg_dim);
    pill(B_LEFT, 0, t->button_bg, t->fg);
    chevron(button_rect(B_LEFT), -1, t->fg);
    pill(B_RIGHT, 0, t->button_bg, t->fg);
    chevron(button_rect(B_RIGHT), 1, t->fg);
}

static void doc_draw(void)
{
    const struct theme *t = T();
    int bottom = view_bottom(), lh = line_h(), top = BAR_H + PAD_TOP - scroll;
    long first = (BAR_H - top) / lh - 1;
    for (size_t l = first > 0 ? (size_t)first : 0; l < doc.buf.nlines; l++) {
        int y = top + (int)l * lh;
        if (y >= bottom)
            break;
        line_draw(l, y + LINE_GAP / 2, t->fg);
    }
    if (editing) {
        size_t l = buf_line_of(&doc.buf, cursor);
        int x = MARGIN + buf_x_of(&doc.buf, cursor), y = top + (int)l * lh;
        if (x > canvas.w - 6)
            x = canvas.w - 6;
        gfx_fill_rect(&canvas, x, y + 4, 3, lh - 8, t->accent);
    } else if (!doc.buf.len) {
        paragraph(BAR_H + 200, "This file is empty. Tap Edit to write in it.", t->fg_dim);
    }
    thumb_draw(bottom, (int)doc.buf.nlines * lh + PAD_TOP, gfx_mix(t->fg, t->view_bg, 90));
    if (editing)
        tools_draw(doc.buf.nundo, doc.buf.nredo);
}

/* A Word document: on white paper, whatever the theme, as it was written to look. */
static void word_draw(void)
{
    const struct theme *t = T();
    struct gfx_surface paper = gfx_sub(&canvas, (struct gfx_rect){ 0, BAR_H, canvas.w, view_bottom() - BAR_H });
    gfx_fill_rect(&paper, 0, 0, paper.w, paper.h, PAGE_PAPER);
    page_draw(doc.layout, &paper, scroll);
    int from = 0, to = 0, x, y, h;
    if (editing) {
        sel_range(&from, &to);
        if (to > from)
            page_mark(doc.layout, &paper, scroll, doc.pos.uid, from, to, t->accent_bg);
        if (page_cursor(doc.layout, doc.pos.uid, doc.pos.off, &x, &y, &h))
            gfx_fill_rect(&paper, x - 1, y - scroll + 2, 3, h - 4, 0x1a5fb4u);
    }
    thumb_draw(view_bottom(), page_height(doc.layout), 0xa0a0a0u);
    if (!editing)
        return;
    tools_draw(dx_can_undo(doc.edit), dx_can_redo(doc.edit));
    unsigned on = dx_flags(doc.edit, doc.pos.uid, from, to);
    static const struct { int id, flag; const char *label; } letter[3] = {
        { B_BOLD, RUN_BOLD, "B" }, { B_ITALIC, RUN_ITALIC, "I" }, { B_UNDER, RUN_UNDERLINE, "U" },
    };
    for (int i = 0; i < 3; i++) {
        int lit = (on & (unsigned)letter[i].flag) != 0;
        pill(letter[i].id, letter[i].label, lit ? t->accent_bg : t->button_bg, lit ? t->accent_fg : t->fg);
    }
    struct gfx_rect u = button_rect(B_UNDER);
    gfx_fill_rect(&canvas, u.x + u.w / 2 - 12, u.y + u.h - 16, 24, 3, on & RUN_UNDERLINE ? t->accent_fg : t->fg);
    const struct dx_block *b = dx_find(doc.word, doc.pos.uid);
    int style = b ? b->style : 0, list = dx_list_of(doc.word, doc.pos.uid);
    pill(B_STYLE, style == 1 ? "Heading 1" : style == 2 ? "Heading 2" : style ? "Heading" : "Text",
         style ? t->accent_bg : t->button_bg, style ? t->accent_fg : t->fg);
    pill(B_LIST, list == 1 ? "Bullets" : list == 2 ? "Numbers" : "No list", list ? t->accent_bg : t->button_bg,
         list ? t->accent_fg : t->fg);
}

static void sheet_draw(void)
{
    const struct theme *t = T();
    grid_follow();
    sheet_ui_draw(&grid, &canvas);
    if (!editing)
        return;
    tools_draw(xl_can_undo(doc.book) || grid.typing, xl_can_redo(doc.book));
    static const char *const keys[KEYS] = { "=", "+", TEXT_MINUS, TEXT_TIMES, TEXT_DIVIDE, "(", ")", ":", "SUM" };
    for (int k = 0; k < KEYS; k++)
        pill(B_KEY + k, keys[k], t->button_bg, t->fg);
}

static void pdf_draw(void)
{
    const struct theme *t = T();
    struct gfx_surface desk = gfx_sub(&canvas, (struct gfx_rect){ 0, BAR_H, canvas.w, view_bottom() - BAR_H });
    gfx_fill_rect(&desk, 0, 0, desk.w, desk.h, 0x5e5c64u);
    if (pdf.px) {
        /* a picture smaller than the view sits in its middle */
        int left = pdf.w < desk.w ? (desk.w - pdf.w) / 2 : -pdf.x;
        int top = pdf.h < desk.h ? (desk.h - pdf.h) / 2 : -pdf.y;
        int x0 = left > 0 ? left : 0, x1 = left + pdf.w < desk.w ? left + pdf.w : desk.w;
        for (int y = top > 0 ? top : 0; x1 > x0 && y < desk.h && y < top + pdf.h; y++)
            memcpy(desk.px + (size_t)y * (size_t)desk.stride + x0,
                   pdf.px + (size_t)(y - top) * (size_t)pdf.w + (x0 - left), (size_t)(x1 - x0) * sizeof(*desk.px));
    }
    int y = view_bottom();
    gfx_fill_rect(&canvas, 0, y, canvas.w, TOOL_H, t->headerbar_bg);
    gfx_fill_rect(&canvas, 0, y, canvas.w, 1, t->headerbar_border);
    pill(B_PREV, "Prev",t->button_bg, pdf.page > 1 ? t->fg : t->fg_dim);
    pill(B_NEXT, "Next", t->button_bg, pdf.page < pdf.pages ? t->fg : t->fg_dim);
    pill(B_ZOOM, pdf.zoom > 1 ? "Fit" : "Zoom", pdf.zoom > 1 ? t->accent_bg : t->button_bg,
         pdf.zoom > 1 ? t->accent_fg : t->fg);
    char where[32] = "";
    if (pdf.pages)
        snprintf(where, sizeof(where), "%d / %d", pdf.page, pdf.pages);
    int from = button_rect(B_PREV).x + button_rect(B_PREV).w, to = button_rect(B_NEXT).x;
    text_draw(&canvas, (from + to - text_width(where, TEXT_BOLD)) / 2, y + (TOOL_H - text_height(TEXT_BOLD)) / 2, where,
              TEXT_BOLD, t->fg);
}

static void draw(void)
{
    const struct theme *t = T();
    gfx_fill_rect(&canvas, 0, 0, canvas.w, canvas.h, page == P_DOC ? t->view_bg : t->window_bg);
    if (page == P_HOME)
        home_draw();
    else if (page == P_DOC)
        doc_draw();
    else if (page == P_WORD)
        word_draw();
    else if (page == P_SHEET)
        sheet_draw();
    else if (page == P_PDF)
        pdf_draw();
    else
        paragraph(BAR_H + 300, cant_why, t->fg_dim);
    bar_draw();                                 /* after the text, which scrolls under it */
    if (toast[0]) {
        int w = text_width(toast, TEXT_SMALL) + 48;
        if (w > canvas.w - 2 * MARGIN)
            w = canvas.w - 2 * MARGIN;
        int y = (page == P_DOC || page == P_WORD || page == P_PDF ? view_bottom() : canvas.h) - 76;
        if (page == P_SHEET)
            y = sheet_ui_bar_rect(&grid).y - 68;
        gfx_fill_round_rect(&canvas, (canvas.w - w) / 2, y, w, 56, 28, t->dialog_bg);
        text_draw_fit(&canvas, (canvas.w - w) / 2 + 24, y + (56 - text_height(TEXT_SMALL)) / 2, toast, w - 48,
                      TEXT_SMALL, t->fg);
    }
    if (sheet == ASK_SAVE) {
        gfx_darken(&canvas, 0, 0, canvas.w, canvas.h, 120);
        struct gfx_rect r = sheet_rect();
        gfx_fill_round_rect(&canvas, r.x, r.y, r.w, r.h + 32, 32, t->dialog_bg);
        text_draw(&canvas, MARGIN, r.y + 28, "Save your changes?", TEXT_BOLD, t->fg);
        static const char *const labels[3] = { "Save", "Discard changes", "Cancel" };
        for (int k = 0; k < 3; k++) {
            struct gfx_rect it = sheet_item(k);
            text_draw(&canvas, it.x, it.y + (it.h - text_height(TEXT_BODY)) / 2, labels[k], TEXT_BODY,
                      k == 1 ? t->destructive : k == 0 ? t->accent : t->fg);
        }
    }
    if (naming) {
        wg_dialog_layout(&dialog, canvas.w, canvas.h);
        wg_dialog_show(&canvas, &dialog);
    }
    k86_present(0, 0, canvas.w, canvas.h);
}

/* --- editing -------------------------------------------------------------------------- */

static void edit(size_t pos, size_t ndel, const uint32_t *ins, size_t nins)
{
    if (doc.buf.len - ndel + nins > SIZE_LIMIT) {
        say("That's as big as LiteSuite goes.");
        return;
    }
    if (buf_replace(&doc.buf, pos, ndel, ins, nins)) {
        say("There isn't enough memory.");
        return;
    }
    cursor = pos + nins;
    want_x = -1;
    toast[0] = 0;
    show_cursor();
}

static void move_to(size_t pos)
{
    cursor = pos;
    want_x = -1;
    show_cursor();
}

static void move_lines(int by)
{
    long l = (long)buf_line_of(&doc.buf, cursor);
    int x = want_x >= 0 ? want_x : buf_x_of(&doc.buf, cursor);
    l += by;
    if (l < 0)
        l = 0;
    if (l >= (long)doc.buf.nlines)
        l = (long)doc.buf.nlines - 1;
    move_to(buf_pos_at(&doc.buf, (size_t)l, x));
    want_x = x;
}

static void history(long to)
{
    if (to >= 0)
        move_to((size_t)to);
}

/* --- going back ----------------------------------------------------------------------- */

static void ask_about_changes(enum after a)
{
    after = a;
    sheet = ASK_SAVE;
}

/* 1 if the app should now end. */
static int leave_doc(int started_for_it)
{
    if (doc.from_files) {
        k86_log("litesuite: back to Files");
        k86_app_open("Files");
        go_home();
        return started_for_it;
    }
    go_home();
    return 0;
}

static int started_by_files;            /* we were opened for a file: Back from it closes us */

/* The bar's arrow. */
static int go_back(void)
{
    if ((page == P_DOC || page == P_WORD || page == P_SHEET) && editing) {
        if (!typed_in())
            return 0;
        if (unsaved()) {
            ask_about_changes(AFTER_VIEW);
        } else if (doc.untitled) {
            go_home();
        } else {
            editing = keyboard = 0;
            doc.anchor = -1;
            scroll_to(scroll);
        }
        return 0;
    }
    if (page != P_HOME)
        return leave_doc(started_by_files);
    return 0;
}

static void sheet_choice(int k)
{
    sheet = NO_SHEET;
    if (k == 0) {
        if (save())
            carry_on();
    } else if (k == 1) {
        enum after a = after;
        k86_log("litesuite: changes discarded");
        saved_now();                            /* nothing to keep */
        if (a == AFTER_VIEW) {
            after = AFTER_NOTHING;
            if (doc.untitled) {
                go_home();
            } else {
                struct place p = doc.at;
                int from_files = doc.from_files, at = scroll;
                open_place(&p, from_files);     /* as it is on the disk */
                scroll_to(at);
            }
        } else {
            carry_on();
        }
    } else {
        after = AFTER_NOTHING;
    }
}

static int press_button(int id)
{
    if (id == B_BACK)
        return go_back();
    if (id == B_ACTION) {
        if (!editing && page == P_WORD) {
            word_edit();
        } else if (!editing && page == P_SHEET) {
            editing = 1;
            keyboard = 0;                       /* it comes with a tap on a cell */
            k86_log("litesuite: editing");
        } else if (!editing) {
            editing = keyboard = 1;
            /* the cursor starts where you're reading, not off the screen */
            size_t l = (size_t)((scroll + line_h() - 1) / line_h());
            cursor = buf_pos_at(&doc.buf, l, 100000);
            want_x = -1;
        } else if (unsaved() || doc.untitled) {
            save();
        }
    } else if (id == B_NEWDOC) {
        started_by_files = 0;
        new_word();
    } else if (id == B_NEWSHEET) {
        started_by_files = 0;
        new_sheet();
    } else if (id == B_NEW) {
        started_by_files = 0;
        new_doc();
    } else if (id == B_FILES) {
        k86_app_open("Files");
    } else if (id == B_PREV || id == B_NEXT) {
        pdf_goto(&pdf, pdf.page + (id == B_NEXT ? 1 : -1));
    } else if (id == B_ZOOM) {
        pdf_set_zoom(&pdf, pdf.zoom > 1 ? 1 : 2);
    } else if (id >= B_ROW && id < B_ROW + nrecent) {
        started_by_files = 0;
        open_place(&recent[id - B_ROW], 0);
    } else if (page == P_SHEET && ((id >= B_UNDO && id <= B_RIGHT) || (id >= B_KEY && id < B_KEY + KEYS))) {
        grid_follow();
        if (id == B_UNDO || id == B_REDO) {
            sheet_ui_history(&grid, id == B_REDO);
        } else if (id == B_LEFT || id == B_RIGHT) {
            sheet_ui_key(&grid, id == B_LEFT ? KEY_LEFT : KEY_RIGHT);
        } else {
            static const char *const put[KEYS - 1] = { "=", "+", "-", "*", "/", "(", ")", ":" };
            grid.keyboard = keyboard = 1;
            if (id == B_KEY + KEYS - 1)
                sheet_ui_sum(&grid);
            else
                sheet_ui_insert(&grid, put[id - B_KEY]);
        }
        grid_after();
    } else if (page == P_WORD && (id == B_UNDO || id == B_REDO)) {
        word_history(id == B_REDO);
    } else if (page == P_WORD && (id == B_LEFT || id == B_RIGHT)) {
        word_arrow(id == B_LEFT ? -1 : 1);
    } else if (id >= B_BOLD && id <= B_LIST) {
        word_format(id);
    } else if (id == B_UNDO) {
        history(buf_undo(&doc.buf));
    } else if (id == B_REDO) {
        history(buf_redo(&doc.buf));
    } else if (id == B_LEFT && cursor > 0) {
        move_to(cursor - 1);
    } else if (id == B_RIGHT && cursor < doc.buf.len) {
        move_to(cursor + 1);
    }
    return 0;
}

/* --- input ---------------------------------------------------------------------------- */

static void dialog_choice(int chosen)
{
    if (chosen == WG_DIALOG_NONE)
        return;
    if (chosen == 0) {
        naming = 0;
        after = AFTER_NOTHING;
    } else {
        save_as_named();
    }
}

static int pointer(const struct k86_event *ev)
{
    struct wg_pointer p = wg_pointer_make(ev->x, ev->y, ev->buttons, ev->changed, ev->time_ms);
    if (naming) {
        dialog_choice(wg_dialog_pointer(&dialog, &p));
        draw();
        return 0;
    }
    if (sheet != NO_SHEET) {
        if (p.up) {
            struct gfx_rect r = sheet_rect();
            int chosen = !inside(r, p.x, p.y) ? 2 : -1;
            for (int k = 0; k < 3; k++)
                if (inside(sheet_item(k), p.x, p.y))
                    chosen = k;
            if (chosen >= 0) {
                sheet_choice(chosen);
                draw();
            }
        }
        return 0;
    }
    if (p.down) {
        glide = 0;
        held = button_at(p.x, p.y);
        pressed = 1;
        dragged = 0;
        press_x = p.x;
        press_y = last_y = p.y;
        last_x = p.x;
        press_scroll = scroll;
        vel = vel_x = 0;
        if (page == P_SHEET) {
            grid_follow();
            sheet_ui_drag_start(&grid, p.x, p.y);
        }
        last_move = ev->time_ms;
        picking = 0;
        may_pick = !held && page == P_WORD && editing && p.y >= BAR_H && p.y < view_bottom();
        down_since = k86_uptime_ms();
        if (held)
            draw();
        return 0;
    }
    if (!pressed)
        return 0;
    if (p.held) {
        if (picking) {
            word_pick_more(p.x, p.y);
            draw();
            return 0;
        }
        if (!dragged && (abs(p.y - press_y) > TAP_SLOP ||
                         abs(p.x - press_x) > (page == P_SHEET ? 1 : 3) * TAP_SLOP)) {
            dragged = 1;
            may_pick = 0;
            if (held) {
                held = B_NONE;
                draw();
            }
        }
        if (dragged && page == P_SHEET) {         /* a spreadsheet goes both ways */
            int dt = ev->time_ms - last_move ? (int)(ev->time_ms - last_move) : 1;
            grid_follow();
            sheet_ui_drag(&grid, p.x - last_x, p.y - last_y);
            vel = (p.y - last_y) * 256 * GLIDE_MS / dt;
            vel_x = (p.x - last_x) * 256 * GLIDE_MS / dt;
            last_x = p.x;
            last_y = p.y;
            last_move = ev->time_ms;
            draw();
        } else if (dragged && page == P_PDF) {    /* both ways */
            pdf_pan(&pdf, p.x - last_x, p.y - last_y, canvas.w, view_bottom() - BAR_H);
            last_x = p.x;
            last_y = p.y;
            draw();
        } else if (dragged && (page == P_DOC || page == P_WORD)) {
            uint32_t dt = ev->time_ms - last_move ? ev->time_ms - last_move : 1;
            vel = (last_y - p.y) * 256 * GLIDE_MS / (int)dt;
            last_y = p.y;
            last_move = ev->time_ms;
            scroll_to(press_scroll + press_y - p.y);
            draw();
        }
        return 0;
    }
    pressed = 0;
    may_pick = 0;
    int id = held, end = 0;
    held = B_NONE;
    if (picking) {
        picking = 0;
    } else if (dragged && page == P_PDF && pdf.zoom == 1 && press_y >= BAR_H && abs(p.x - press_x) > SWIPE &&
               abs(p.x - press_x) > 2 * abs(p.y - press_y)) {
        pdf_goto(&pdf, pdf.page + (p.x < press_x ? 1 : -1));
    } else if (dragged) {
        glide = (page == P_DOC || page == P_WORD || page == P_SHEET) && ev->time_ms - last_move < 80 &&
                (abs(vel) > 256 || (page == P_SHEET && abs(vel_x) > 256));
    } else if (id) {
        if (inside(button_rect(id), p.x, p.y))
            end = press_button(id);
    } else if (page == P_DOC && editing && p.y >= BAR_H && p.y < view_bottom()) {
        int l = (p.y - BAR_H - PAD_TOP + scroll) / line_h();
        cursor = buf_pos_at(&doc.buf, l > 0 ? (size_t)l : 0, p.x - MARGIN);
        want_x = -1;
        keyboard = 1;
    } else if (page == P_WORD && editing && p.y >= BAR_H && p.y < view_bottom()) {
        word_tap(p.x, p.y);
    } else if (page == P_SHEET && p.y >= BAR_H && p.y < view_bottom()) {
        grid_follow();
        int had = grid.keyboard;
        sheet_ui_tap(&grid, p.x, p.y);
        grid_after();
        if (!had && editing && keyboard) {
            grid_follow();                      /* the keyboard will cover some cells */
            sheet_ui_show(&grid);
        }
    }
    if (!end)
        draw();
    return end;
}

static int key(const struct key_event *k)
{
    if (!k->pressed)
        return 0;
    if (naming) {
        dialog_choice(wg_dialog_key(&dialog, k));
        draw();
        return 0;
    }
    if (sheet != NO_SHEET) {
        if (k->key == KEY_ESC)
            sheet_choice(2);
        draw();
        return 0;
    }
    if (k->key == KEY_ESC) {                    /* the phone's Back: the keyboard first */
        int end = 0;
        if ((page == P_DOC || page == P_WORD || page == P_SHEET) && editing && keyboard)
            keyboard = 0;
        else
            end = go_back();
        if (!end)
            draw();
        return end;
    }
    if (page == P_PDF) {
        if (k->key == KEY_LEFT || k->key == KEY_PAGEUP)
            pdf_goto(&pdf, pdf.page - 1);
        else if (k->key == KEY_RIGHT || k->key == KEY_PAGEDOWN)
            pdf_goto(&pdf, pdf.page + 1);
        else if (k->key == KEY_UP || k->key == KEY_DOWN)
            pdf_pan(&pdf, 0, k->key == KEY_UP ? 120 : -120, canvas.w, view_bottom() - BAR_H);
        else if (k->ascii == 'z')
            pdf_set_zoom(&pdf, pdf.zoom > 1 ? 1 : 2);
        draw();
        return 0;
    }
    if (page == P_SHEET) {
        grid_follow();
        if (!sheet_ui_key(&grid, k->key) && editing && text_typable(k->ascii) && !(k->mods & (MOD_CTRL | MOD_ALT)))
            sheet_ui_type(&grid, text_codepoint(k->ascii));
        grid_after();
        draw();
        return 0;
    }
    if (page == P_WORD && editing) {
        uint32_t c = 0;
        int start, finish;
        if (k->key == KEY_ENTER) {
            word_enter();
        } else if (k->key == KEY_TAB) {
            c = '\t';
        } else if (k->key == KEY_BACKSPACE) {
            word_replace(0, 0, -1);
        } else if (k->key == KEY_DELETE) {
            word_replace(0, 0, 1);
        } else if (k->key == KEY_LEFT || k->key == KEY_RIGHT) {
            word_arrow(k->key == KEY_LEFT ? -1 : 1);
        } else if (k->key == KEY_UP || k->key == KEY_DOWN) {
            word_up_down(k->key == KEY_UP ? -1 : 1);
        } else if (k->key == KEY_PAGEUP || k->key == KEY_PAGEDOWN) {
            scroll_to(scroll + (k->key == KEY_PAGEUP ? -1 : 1) * (view_bottom() - BAR_H - 80));
        } else if (k->key == KEY_HOME || k->key == KEY_END) {
            page_line_ends(doc.layout, doc.pos, &start, &finish);
            word_to_place((struct dx_pos){ doc.pos.uid, k->key == KEY_HOME ? start : finish });
        } else if (text_typable(k->ascii) && !(k->mods & (MOD_CTRL | MOD_ALT))) {
            c = text_codepoint(k->ascii);
        }
        if (c)
            word_replace(&c, 1, 0);
        draw();
        return 0;
    }
    if (page == P_WORD) {
        int by = k->key == KEY_UP || k->key == KEY_DOWN ? 120 : canvas.h - BAR_H - 80;
        if (k->key == KEY_UP || k->key == KEY_PAGEUP)
            scroll_to(scroll - by);
        else if (k->key == KEY_DOWN || k->key == KEY_PAGEDOWN)
            scroll_to(scroll + by);
        else if (k->key == KEY_HOME)
            scroll_to(0);
        else if (k->key == KEY_END)
            scroll_to(scroll_max());
        draw();
        return 0;
    }
    if (page != P_DOC)
        return 0;
    int rows = (view_bottom() - BAR_H) / line_h() - 1;
    if (!editing) {
        if (k->key == KEY_UP || k->key == KEY_DOWN)
            scroll_to(scroll + (k->key == KEY_UP ? -line_h() : line_h()));
        else if (k->key == KEY_PAGEUP || k->key == KEY_PAGEDOWN)
            scroll_to(scroll + (k->key == KEY_PAGEUP ? -rows : rows) * line_h());
        draw();
        return 0;
    }
    uint32_t c = 0;
    if (k->key == KEY_ENTER) {
        c = '\n';
    } else if (k->key == KEY_TAB) {
        c = '\t';
    } else if (k->key == KEY_BACKSPACE) {
        if (cursor)
            edit(cursor - 1, 1, 0, 0);
    } else if (k->key == KEY_DELETE) {
        if (cursor < doc.buf.len) {
            edit(cursor, 1, 0, 0);
        }
    } else if (k->key == KEY_LEFT) {
        if (cursor)
            move_to(cursor - 1);
    } else if (k->key == KEY_RIGHT) {
        if (cursor < doc.buf.len)
            move_to(cursor + 1);
    } else if (k->key == KEY_UP || k->key == KEY_DOWN) {
        move_lines(k->key == KEY_UP ? -1 : 1);
    } else if (k->key == KEY_PAGEUP || k->key == KEY_PAGEDOWN) {
        move_lines(k->key == KEY_PAGEUP ? -rows : rows);
    } else if (k->key == KEY_HOME) {
        move_to(doc.buf.line[buf_line_of(&doc.buf, cursor)]);
    } else if (k->key == KEY_END) {
        move_to(buf_line_last(&doc.buf, buf_line_of(&doc.buf, cursor)));
    } else if (text_typable(k->ascii) && !(k->mods & (MOD_CTRL | MOD_ALT))) {
        c = text_codepoint(k->ascii);
    }
    if (c)
        edit(cursor, 0, &c, 1);
    draw();
    return 0;
}

/* A file from another app (Files). 1 if there was one. */
static int take_file(void)
{
    struct k86_open_request r;
    if (k86_take_open(&r))
        return 0;
    next_open = r;
    naming = 0;
    after = AFTER_OPEN;
    if (unsaved()) {
        struct place p = { .vol = r.volume };
        snprintf(p.dir, sizeof(p.dir), "%s", r.dir);
        snprintf(p.name, sizeof(p.name), "%s", r.name);
        if (!doc.untitled && same_place(&p, &doc.at)) {
            after = AFTER_NOTHING;              /* the one being edited: stay as we are */
            doc.from_files = 1;
        } else {
            sheet = ASK_SAVE;
        }
    } else {
        sheet = NO_SHEET;
        carry_on();
    }
    return 1;
}

static void timer(void)
{
    uint32_t now = k86_uptime_ms();
    int redraw = 0;
    if (may_pick && now - down_since >= PICK_MS) {
        may_pick = 0;
        if (pressed && !dragged && (picking = word_pick()))
            redraw = 1;
    }
    if (glide && page == P_SHEET) {
        grid_follow();
        sheet_ui_drag(&grid, vel_x / 256, vel / 256);
        vel = vel * 15 / 16;
        vel_x = vel_x * 15 / 16;
        if (abs(vel) < 200 && abs(vel_x) < 200)
            glide = 0;
        redraw = 1;
    } else if (glide) {
        scroll_to(scroll + vel / 256);
        vel = vel * 15 / 16;
        if (abs(vel) < 200)
            glide = 0;
        redraw = 1;
    }
    if (pdf_follow())
        redraw = 1;
    if (toast[0] && (int32_t)(now - toast_until) >= 0) {
        toast[0] = 0;
        redraw = 1;
    }
    if (redraw)
        draw();
}

static void timer_follow(void)
{
    static uint32_t was;
    uint32_t want = glide ? GLIDE_MS : may_pick ? 50 : page == P_PDF && pdf_busy(&pdf) ? PDF_TICK_MS
                  : toast[0] ? 250 : 0;
    if (want != was) {
        was = want;
        k86_timer_set(want);
    }
}

int main(void)
{
    if (k86_window_open(&win))
        return 1;
    canvas = (struct gfx_surface){ win.canvas, win.w, win.h, win.stride };
    k86_window_bare(1);                         /* no header bar: we draw our own */
    char home[K86_PATH_MAX];
    home_vol = k86_home(home);
    if (home_vol >= 0)
        snprintf(home_dir, sizeof(home_dir), "%s", home);
    else
        home_vol = 0;
    state_load();
    pdf_close(&pdf);                            /* copies left by a run that was stopped */
    import_inbox();
    started_by_files = take_file();
    draw();
    k86_log("litesuite: ready");

    for (;;) {
        struct k86_event ev;
        int typing = naming || ((page == P_DOC || page == P_WORD || page == P_SHEET) && editing && keyboard &&
                                sheet == NO_SHEET);
        k86_back_wanted(page != P_HOME || naming || sheet != NO_SHEET);
        k86_keyboard_wanted(typing);
        ring_follow();
        timer_follow();
        if (k86_wait_event(&ev))
            return 1;
        int end = 0;
        switch (ev.type) {
        case K86_EVENT_POINTER: end = pointer(&ev); break;
        case K86_EVENT_KEY:     end = key(&ev.key); break;
        case K86_EVENT_TIMER:   timer(); break;
        case K86_EVENT_SCROLL:
            if (page == P_SHEET) {
                grid_follow();
                sheet_ui_drag(&grid, 0, -ev.id * 120);
            }
            scroll_to(scroll + ev.id * 120);
            draw();
            break;
        case K86_EVENT_OPEN:
            if (take_file())
                draw();
            break;
        case K86_EVENT_THEME:   draw(); break;
        case K86_EVENT_RESIZE: {
            int wider = ev.x != canvas.w;
            canvas.w = ev.x;
            canvas.h = ev.y;
            if (page == P_WORD) {
                if (wider) {
                    struct page_layout *again = page_make(doc.word, canvas.w, still_here);
                    if (again) {
                        page_free(doc.layout);
                        doc.layout = again;
                    }
                }
                if (editing && keyboard)
                    show_cursor();
                else
                    scroll_to(scroll);
            }
            if (page == P_SHEET) {
                grid_follow();
                if (editing && keyboard)
                    sheet_ui_show(&grid);
            }
            if (page == P_PDF) {
                pdf_set_width(&pdf, canvas.w);
                pdf_pan(&pdf, 0, 0, canvas.w, view_bottom() - BAR_H);
            }
            if (page == P_DOC) {
                if (wider)
                    buf_rewrap(&doc.buf, text_width_px());
                if (editing && keyboard)
                    show_cursor();
                else
                    scroll_to(scroll);
            }
            draw();
            break;
        }
        case K86_EVENT_CLOSE:
            rescue();
            if (page == P_PDF)
                pdf_close(&pdf);
            return 0;
        default:
            break;
        }
        if (end)
            return 0;
    }
}

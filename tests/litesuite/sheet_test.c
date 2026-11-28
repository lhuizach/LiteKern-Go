/* Spreadsheets: reading, formulas, number formats, typing, changing, saving, and
 * damaged files. Run by test.sh:  sheet_test SAMPLES SAVED */
#include "xlsx.h"
#include "formula.h"
#include "xlfmt.h"
#include "zip.h"
#include "sheetui.h"
#include "kernel/input.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, fails;
static const char *samples, *saved_dir;

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        fails++;
        printf("FAIL  %s\n", what);
    }
}

static void check_str(const char *got, const char *want, const char *what)
{
    checks++;
    if (strcmp(got, want)) {
        fails++;
        printf("FAIL  %s: got \"%s\", wanted \"%s\"\n", what, got, want);
    }
}

static uint8_t *load(const char *dir, const char *name, size_t *len)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE *f = fopen(path, "rb");
    if (!f) {
        printf("no %s\n", path);
        exit(1);
    }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    uint8_t *v = malloc((size_t)n + 1);
    if (fread(v, 1, (size_t)n, f) != (size_t)n)
        exit(1);
    fclose(f);
    *len = (size_t)n;
    return v;
}

static void keep(const char *name, const uint8_t *data, size_t len)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", saved_dir, name);
    FILE *f = fopen(path, "wb");
    if (!f || fwrite(data, 1, len, f) != len)
        exit(1);
    fclose(f);
}

static struct xl_book *open_sample(const char *name)
{
    size_t len;
    const char *why = 0;
    uint8_t *file = load(samples, name, &len);
    struct xl_book *b = xl_open(file, len, &why, 0);
    if (!b) {
        printf("FAIL  open %s: %s\n", name, why ? why : "?");
        exit(1);
    }
    return b;
}

static struct xl_book *blank(void)
{
    size_t len = 0;
    const char *why = 0;
    uint8_t *file = xl_blank(&len);
    struct xl_book *b = file ? xl_open(file, len, &why, 0) : 0;
    if (!b) {
        printf("FAIL  blank: %s\n", why ? why : "?");
        exit(1);
    }
    return b;
}

/* "B6" on a sheet */
static void at(const char *ref, int *row, int *col)
{
    int c = 0, i = 0;
    while (ref[i] >= 'A' && ref[i] <= 'Z')
        c = c * 26 + ref[i++] - 'A' + 1;
    *col = c - 1;
    *row = atoi(ref + i) - 1;
}

static int set_on(struct xl_book *b, int sheet, const char *ref, const char *typed)
{
    int r, c;
    at(ref, &r, &c);
    return xl_set(b, sheet, r, c, typed);
}

static int set(struct xl_book *b, const char *ref, const char *typed) { return set_on(b, 0, ref, typed); }

static const char *shown_on(struct xl_book *b, int sheet, const char *ref)
{
    static char out[4][2048];
    static int k;
    int r, c;
    at(ref, &r, &c);
    k = (k + 1) % 4;
    xl_shown(b, xl_get(&b->sheet[sheet], r, c), out[k], sizeof(out[k]));
    return out[k];
}

static const char *shown(struct xl_book *b, const char *ref) { return shown_on(b, 0, ref); }

static const char *entry(struct xl_book *b, const char *ref)
{
    static char out[2048];
    int r, c;
    at(ref, &r, &c);
    xl_entry(b, xl_get(&b->sheet[0], r, c), out, sizeof(out));
    return out;
}

/* --- formulas ------------------------------------------------------------------------- */

static void test_formulas(void)
{
    struct xl_book *b = blank();
    static const char *const data[][2] = {
        { "A1", "10" }, { "A2", "20" }, { "A3", "words" }, { "A4", "" }, { "A5", "30" }, { "B1", "5" }, { "B2", "TRUE" },
        { "B3", "'7" },
    };
    for (unsigned i = 0; i < sizeof(data) / sizeof(*data); i++)
        set(b, data[i][0], data[i][1]);
    static const char *const sums[][2] = {
        { "=1+2*3", "7" }, { "=(1+2)*3", "9" }, { "=-2^2", "4" }, { "=2^3^2", "64" }, { "=10/4", "2.5" },
        { "=1/0", "#DIV/0!" }, { "=50%*A1", "5" }, { "=A1+A2*B1", "110" }, { "=$A$1+A$2", "30" },
        { "=a1+a2", "30" }, { "=SUM(A1:A5)", "60" }, { "=sum(a1:a5, 4)", "64" }, { "=SUM(A5:A1)", "60" },
        { "=AVERAGE(A1:A5)", "20" }, { "=MIN(A1:A5)", "10" }, { "=MAX(A1:A5,99)", "99" }, { "=COUNT(A1:B3)", "3" },
        { "=COUNTA(A1:B3)", "6" }, { "=SUM(A:A)", "60" }, { "=SUM(2:2)", "20" }, { "=SUM(A1:B2)", "35" },
        { "=IF(A1>5,\"yes\",\"no\")", "yes" }, { "=IF(A1<5,\"yes\",\"no\")", "no" }, { "=IF(A1<5,1)", "FALSE" },
        { "=IF(B1=0,0,A1/B1)", "2" }, { "=IF(A4=0,\"empty\",1/A4)", "empty" }, { "=IF(1,A1,1/0)", "10" },
        { "=A3&\" and \"&A1", "words and 10" }, { "=A1&A2", "1020" }, { "=\"say \"\"hi\"\"\"", "say \"hi\"" },
        { "=A3+1", "#VALUE!" }, { "=B3+1", "8" }, { "=SUM(B3)", "0" }, { "=SUM(\"3\",TRUE)", "4" },
        { "=A1=10", "TRUE" }, { "=A1<>10", "FALSE" }, { "=A1<=10", "TRUE" }, { "=\"abc\"=\"ABC\"", "TRUE" },
        { "=\"a\">5", "TRUE" }, { "=A4=\"\"", "TRUE" }, { "=ROUND(2.675,2)", "2.68" }, { "=ROUND(-1.005,2)", "-1.01" },
        { "=ROUND(1234,-2)", "1200" }, { "=INT(-2.5)", "-3" }, { "=ABS(-4)", "4" }, { "=SQRT(16)", "4" },
        { "=SQRT(-1)", "#NUM!" }, { "=AND(A1>1,B1>1)", "TRUE" }, { "=OR(A1>99,B1>99)", "FALSE" }, { "=NOT(B2)", "FALSE" },
        { "=SUM(A1,,A2)", "30" }, { "=A99", "0" }, { "=0.1+0.2", "0.3" }, { "=1e3+1", "1001" },
        { "=SUM(A1:A2", "30" }, { "=Sheet1!A1*2", "20" }, { "='Sheet1'!A2", "20" }, { "=#REF!+1", "#REF!" },
        { "=AVERAGE(D1:D9)", "#DIV/0!" }, { "=SUM(A1:A2)*(B1-1)", "120" },
    };
    for (unsigned i = 0; i < sizeof(sums) / sizeof(*sums); i++) {
        int r = set(b, "F1", sums[i][0]);
        check(r == 1 || r == 0, sums[i][0]);
        check_str(shown(b, "F1"), sums[i][1], sums[i][0]);
    }
    set(b, "F1", "=sum(a1:a2");
    check_str(entry(b, "F1"), "=SUM(A1:A2)", "capitals and the closing bracket");

    check(set(b, "G1", "=1+") == XL_BAD_FORMULA, "half a formula");
    check(set(b, "G1", "=(1))") == XL_BAD_FORMULA, "a bracket too many");
    check(set(b, "G1", "=A1:A2") == XL_BAD_FORMULA, "a range alone");
    check(set(b, "G1", "=VLOOKUP(1,A1:B2,2)") == XL_UNKNOWN, "a function we haven't got");
    check(set(b, "G1", "=Nowhere!A1") == XL_UNKNOWN, "a sheet that isn't there");
    check(set(b, "G1", "=G1+1") == XL_CIRCULAR, "its own answer");
    check_str(shown(b, "G1"), "", "a refused formula leaves nothing");
    set(b, "G1", "=H1+1");
    check(set(b, "H1", "=SUM(A1:G1)") == XL_CIRCULAR, "its own answer, the long way");
    check_str(shown(b, "H1"), "", "and nothing there");
    check_str(shown(b, "G1"), "1", "the other one stays");
    check(set(b, "H1", "=IF(A1>0,1,H1)") == 1, "a ring the IF never takes");

    /* a long way down, and a long way up: no stack to run out */
    set(b, "J1", "1");
    char ref[16], text[32];
    for (int i = 2; i <= 1500; i++) {
        snprintf(ref, sizeof(ref), "J%d", i);
        snprintf(text, sizeof(text), "=J%d+1", i - 1);
        set(b, ref, text);
    }
    check_str(shown(b, "J1500"), "1500", "a chain downwards");
    for (int i = 1; i < 1500; i++) {
        snprintf(ref, sizeof(ref), "K%d", i);
        snprintf(text, sizeof(text), "=K%d+1", i + 1);
        set(b, ref, text);
    }
    set(b, "K1500", "1");
    check_str(shown(b, "K1"), "1500", "a chain upwards");
    set(b, "J1", "2");
    check_str(shown(b, "J1500"), "1501", "changing the start changes the end");
    check(set(b, "K1500", "=K1") == XL_CIRCULAR, "a ring 1500 long");
    check_str(shown(b, "K1"), "1500", "refused, nothing moved");
    char deep[600];
    memset(deep, '(', 200);
    strcpy(deep + 200, "1");
    memmove(deep + 1, deep, strlen(deep) + 1);
    deep[0] = '=';
    check(set(b, "L1", deep) == XL_BAD_FORMULA, "too many brackets");
    xl_close(b);

    static const struct { const char *in, *want; int r, c; } shifts[] = {
        { "A1+B2", "B3+C4", 2, 1 }, { "$A1+A$1+$A$1", "$A3+B$1+$A$1", 2, 1 }, { "SUM(A:A)+SUM(1:2)", "SUM(B:B)+SUM(3:4)", 2, 1 },
        { "\"A1\"&'A1'!A1&Sheet2!A1", "\"A1\"&'A1'!B3&Sheet2!B3", 2, 1 }, { "LOG10(A1)*5.5+TRUE", "LOG10(B3)*5.5+TRUE", 2, 1 },
        { "A1", "#REF!", -1, 0 },
    };
    for (unsigned i = 0; i < sizeof(shifts) / sizeof(*shifts); i++) {
        char *got = fm_shift(shifts[i].in, shifts[i].r, shifts[i].c);
        check_str(got ? got : "(none)", shifts[i].want, shifts[i].in);
        free(got);
    }
}

static void test_formats(void)
{
    static const struct { const char *code; double v; const char *want; } t[] = {
        { 0, 5, "5" }, { 0, 2.5, "2.5" }, { 0, 1.0 / 3, "0.33333333333" }, { 0, -1234567, "-1234567" },
        { "General", 1e21, "1E+21" }, { "0", 2.5, "3" }, { "0.00", 2.675, "2.68" }, { "#,##0", 1234567.4, "1,234,567" },
        { "#,##0.00", -1234.5, "-1,234.50" }, { "0%", 0.756, "76%" }, { "0.00%", 0.1, "10.00%" },
        { "#,##0;(#,##0)", -5, "(5)" }, { "0.##", 1.5, "1.5" }, { "0.##", 2, "2" }, { "#.00", 0.5, ".50" },
        { "000", 7, "007" }, { "\"\xc2\xa3\"#,##0.00", 3, "\xc2\xa3" "3.00" }, { "[$\xe2\x82\xac-40C]#,##0", 1500, "\xe2\x82\xac" "1,500" },
        { "#,##0.00\\ \"\xe2\x82\xac\";[Red]\\-#,##0.00\\ \"\xe2\x82\xac\"", -1234.5, "-1,234.50 \xe2\x82\xac" },
        { "#,##0,", 1234567, "1,235" }, { "0.00E+00", 12345, "1.23E+04" }, { "0;-0;\"-\"", 0, "-" },
        { "dd/mm/yyyy", 46353, "27/11/2026" }, { "d mmm yy", 46353, "27 Nov 26" }, { "dddd d mmmm", 46353, "Friday 27 November" },
        { "dd/mm/yyyy", 1, "01/01/1900" }, { "dd/mm/yyyy", 61, "01/03/1900" }, { "dd/mm/yyyy", 60, "29/02/1900" },
        { "h:mm", 0.75, "18:00" }, { "h:mm AM/PM", 0.75, "6:00 PM" }, { "mm:ss", 1.0 / 1440 + 5.0 / 86400, "01:05" },
        { "[h]:mm", 1.5, "36:00" }, { "dd/mm/yyyy h:mm", 46353.5, "27/11/2026 12:00" }, { "dd/mm/yyyy", -1, "########" },
    };
    for (unsigned i = 0; i < sizeof(t) / sizeof(*t); i++) {
        char out[80];
        xlfmt_number(t[i].code, t[i].v, 0, out, sizeof(out));
        check_str(out, t[i].want, t[i].code ? t[i].code : "plain");
    }
    check(xlfmt_date(2026, 11, 27, 0) == 46353, "the day's number");
    check(xlfmt_date(2026, 2, 30, 0) < 0, "no 30 February");
    check(xlfmt_date(1904, 1, 2, 1) == 1, "the Mac's days");
    char out[8];
    xlfmt_number("dddd dddd dddd", 46353, 0, out, sizeof(out));
    check(strlen(out) < sizeof(out), "cut to fit");
}

static void test_typing(void)
{
    struct xl_book *b = blank();
    static const char *const t[][3] = {
        /* typed, shown, what typing it again would take */
        { "12", "12", "12" }, { " -3.5 ", "-3.5", "-3.5" }, { "1,200", "1200", "1200" }, { "1,2", "1,2", "1,2" },
        { "50%", "50%", "50%" }, { "12.5%", "12.50%", "12.5%" }, { "27/11/2026", "27/11/2026", "27/11/2026" },
        { "5/3/27", "05/03/2027", "5/3/2027" }, { "30/2/2026", "30/2/2026", "30/2/2026" }, { "18:30", "18:30", "18:30:00" },
        { "true", "TRUE", "TRUE" }, { "'12", "12", "'12" }, { "'=A1", "=A1", "'=A1" }, { "bonjour", "bonjour", "bonjour" },
        { "\xc5\x93uvre \xe2\x82\xac", "\xc5\x93uvre \xe2\x82\xac", "\xc5\x93uvre \xe2\x82\xac" }, { "=", "=", "'=" },
        { "_x0041_", "_x0041_", "_x0041_" }, { "1.2.3", "1.2.3", "1.2.3" }, { "e5", "e5", "e5" }, { "0x10", "0x10", "0x10" },
        { "nan", "nan", "nan" },
    };
    char ref[8];
    for (unsigned i = 0; i < sizeof(t) / sizeof(*t); i++) {
        snprintf(ref, sizeof(ref), "A%u", i + 1);
        check(set(b, ref, t[i][0]) == 1, t[i][0]);
        check_str(shown(b, ref), t[i][1], t[i][0]);
        check_str(entry(b, ref), t[i][2], t[i][0]);
        check(set(b, ref, entry(b, ref)) == 0, "typed again, nothing changes");
    }
    set(b, "B1", "25%");
    set(b, "B1", "40");
    check_str(shown(b, "B1"), "40%", "a plain number in a percentage cell");
    size_t len = 0;
    uint8_t *out = xl_save(b, &len, 0);
    check(out != 0, "what was typed saves");
    if (out)
        keep("typed.xlsx", out, len);
    free(out);
    xl_close(b);
}

/* --- the sample ----------------------------------------------------------------------- */

static uint8_t *part_of(const uint8_t *file, size_t len, const char *name, size_t *n)
{
    struct zip z;
    return zip_open(&z, file, len) ? 0 : zip_read(&z, name, 1u << 26, n);
}

static int same_part(const uint8_t *a, size_t alen, const uint8_t *b, size_t blen, const char *name)
{
    size_t n = 0, m = 0;
    uint8_t *x = part_of(a, alen, name, &n), *y = part_of(b, blen, name, &m);
    int same = x && y && n == m && !memcmp(x, y, n);
    if (!x && !y)
        same = -1;
    free(x);
    free(y);
    return same;
}

static int has(const uint8_t *file, size_t len, const char *part, const char *text)
{
    size_t n = 0;
    char *p = (char *)part_of(file, len, part, &n);
    int found = p && strstr(p, text) != 0;
    free(p);
    return found;
}

static const char *const PARTS[] = {
    "[Content_Types].xml", "_rels/.rels", "xl/workbook.xml", "xl/_rels/workbook.xml.rels", "xl/worksheets/sheet1.xml",
    "xl/worksheets/sheet2.xml", "xl/styles.xml", "xl/sharedStrings.xml", "xl/calcChain.xml", "xl/media/untouched.bin",
};

static void test_sample(const char *name)
{
    printf("      %s\n", name);
    struct xl_book *b = open_sample(name);
    size_t olen;
    uint8_t *original = load(samples, name, &olen);
    check(b->nsheet == 2 && !strcmp(b->sheet[1].name, "Notes 2"), "two sheets");
    check_str(shown(b, "A1"), "Mati\xc3\xa8re", "a shared string");
    check_str(shown(b, "A5"), "Histoire ", "rich text, without how it's read");
    check_str(shown(b, "D3"), "37.5", "a shared formula's answer");
    check_str(entry(b, "D3"), "=B3*C3", "... and its own formula");
    check_str(entry(b, "D4"), "=B4*C4", "... and the next");
    check_str(shown(b, "B6"), "14.83", "two decimals");
    check_str(shown(b, "B8"), "75%", "percent");
    check_str(shown(b, "C8"), "27/11/2026", "date");
    check_str(shown(b, "D8"), "-1,234.50 \xe2\x82\xac", "euros");
    check_str(shown(b, "A9"), "15", "VLOOKUP keeps the file's answer");
    check_str(shown(b, "D10"), "TRUE", "a yes");
    check_str(shown(b, "D11"), "#DIV/0!", "an error");
    check_str(shown(b, "A12"), "au centre", "an inline string");
    check_str(shown(b, "B12"), "16", "a formula the file gave no answer for");
    check_str(shown(b, "A13"), "a\nb _x0041_", "the _x escapes");
    int r = 8, c = 0;
    check(xl_get(&b->sheet[0], r, c)->flags & XL_CANT, "VLOOKUP is marked");
    check(b->sheet[0].nmerge == 1 && b->sheet[1].has_drawing, "a merge, and a picture noticed");
    check(b->style[1].bold && b->style[1].fill == 0xd9d9d9 && b->style[6].align == 2 && b->style[6].colour == 0xc00000,
          "bold, fill, colour and centring");

    /* saved untouched: every part as it was */
    size_t len = 0;
    uint8_t *out = xl_save(b, &len, 0);
    check(out != 0, "untouched saves");
    for (unsigned i = 0; out && i < sizeof(PARTS) / sizeof(*PARTS); i++)
        check(same_part(original, olen, out, len, PARTS[i]) == 1, PARTS[i]);
    free(out);

    check(!xl_dirty(b), "clean");
    check(set(b, "C9", "1") == XL_CANT_CHANGE, "an array formula's cell");
    check(set(b, "C10", "1") == XL_CANT_CHANGE, "... and the ones it fills");
    check(set(b, "B14", "x") == XL_CANT_CHANGE, "under a merged cell");
    check(set(b, "B2", "15") == 0 && !xl_dirty(b), "the same again is no change");

    check(set(b, "B2", "20") == 1 && xl_dirty(b), "a mark changed");
    check_str(shown(b, "D2"), "80", "its total follows");
    check_str(shown(b, "B6"), "17.06", "and the average");
    check_str(shown(b, "B12"), "21", "and the one with no answer");
    check_str(shown(b, "C12"), "Maths : 20", "and the words");
    check_str(shown_on(b, 1, "A2"), "34.111111111", "and the other sheet");
    check_str(shown(b, "A9"), "15", "VLOOKUP stays");
    check_str(shown(b, "B9"), "30", "what hangs on it too");

    out = xl_save(b, &len, 0);
    check(out != 0, "the change saves");
    if (out) {
        char what[64];
        snprintf(what, sizeof(what), "one-edit-%s", name);
        keep(what, out, len);
        for (unsigned i = 0; i < sizeof(PARTS) / sizeof(*PARTS); i++) {
            const char *p = PARTS[i];
            int s = same_part(original, olen, out, len, p);
            if (!strcmp(p, "xl/styles.xml") || !strcmp(p, "xl/sharedStrings.xml") || !strcmp(p, "xl/media/untouched.bin") ||
                !strcmp(p, "_rels/.rels"))
                check(s == 1, p);
        }
        size_t n;
        uint8_t *gone = part_of(out, len, "xl/calcChain.xml", &n);
        check(!gone && !has(out, len, "[Content_Types].xml", "calcChain") &&
              !has(out, len, "xl/_rels/workbook.xml.rels", "calcChain"), "calcChain taken out");
        free(gone);
        check(has(out, len, "xl/workbook.xml", "fullCalcOnLoad=\"1\""), "Excel is asked to work it all out");
        if (!strcmp(name, "homework.xlsx")) {
            check(has(out, len, "xl/worksheets/sheet1.xml", "VLOOKUP(&quot;Maths&quot;,A2:B4,2,FALSE)</f><v>15</v>"),
                  "the formula we can't do is as it was");
            check(has(out, len, "xl/worksheets/sheet1.xml", "<f t=\"shared\" ref=\"D2:D4\" si=\"0\">B2*C2</f><v>80</v>"),
                  "a moved answer keeps its <f>");
            check(has(out, len, "xl/worksheets/sheet1.xml", "<row r=\"3\"><c r=\"A3\" t=\"s\"><v>5</v></c>"),
                  "an untouched row is byte for byte");
        }
    }
    free(out);

    /* undone: nothing differs */
    int sh;
    check(xl_undo(b, &sh, &r, &c) == 1 && sh == 0 && r == 1 && c == 1, "undo says where");
    check(!xl_dirty(b), "undone is clean");
    check_str(shown(b, "B6"), "14.83", "the average back");
    out = xl_save(b, &len, 0);
    check(out != 0, "undone saves");
    for (unsigned i = 0; out && i < sizeof(PARTS) / sizeof(*PARTS); i++)
        check(same_part(original, olen, out, len, PARTS[i]) == 1, PARTS[i]);
    free(out);
    check(xl_redo(b, &sh, &r, &c) == 1 && xl_dirty(b), "redo");
    check_str(shown(b, "D2"), "80", "redone");
    xl_saved(b);
    check(!xl_dirty(b), "saved");

    /* the shared formula's first cell goes: the others keep theirs */
    check(set(b, "D2", "7") == 1, "the first of a shared formula");
    check_str(entry(b, "D3"), "=B3*C3", "the next keeps its own");
    /* more: new cells and rows, emptying, new formats, words XML minds about */
    set(b, "F20", "tout en bas");
    set(b, "A7", "<&\"> _x000D_ \xc3\xa9");
    set(b, "A2", "");
    set(b, "A12", "");
    set(b, "B20", "75%");
    set(b, "C20", "1/9/2026");
    set(b, "E2", "=D3+D4");
    set_on(b, 1, "C3", "=Sheet1!F20&\"!\"");
    out = xl_save(b, &len, 0);
    check(out != 0, "many changes save");
    if (out) {
        char what[64];
        snprintf(what, sizeof(what), "many-%s", name);
        keep(what, out, len);
        const char *why = 0;
        uint8_t *copy = malloc(len);
        memcpy(copy, out, len);
        struct xl_book *again = xl_open(copy, len, &why, 0);
        check(again != 0, "and open again");
        if (again) {
            check_str(entry(again, "D3"), "=B3*C3", "again: a formula that was shared");
            check_str(shown(again, "F20"), "tout en bas", "again: a new row");
            check_str(shown(again, "A7"), "<&\"> _x000D_ \xc3\xa9", "again: awkward words");
            check_str(shown(again, "A2"), "", "again: emptied");
            check_str(shown(again, "B20"), "75%", "again: percent");
            check_str(shown(again, "C20"), "01/09/2026", "again: date");
            check_str(shown_on(again, 1, "C3"), "tout en bas!", "again: across sheets");
        }
        xl_close(again);
    }
    free(out);
    free(original);
    xl_close(b);
}

static void test_implicit(void)
{
    struct xl_book *b = open_sample("implicit.xlsx");
    check_str(shown(b, "C1"), "3", "cells that don't say where they are");
    check_str(shown(b, "C4"), "5", "... after one that does");
    check_str(shown(b, "A5"), "five", "... and a row");
    set(b, "A2", "9");
    set(b, "A1", "100");
    size_t len = 0;
    uint8_t *out = xl_save(b, &len, 0);
    check(out != 0, "it saves, saying where everything is");
    if (out) {
        keep("implicit.xlsx", out, len);
        check(has(out, len, "xl/worksheets/sheet1.xml", "r=\"C4\""), "the positions written in");
    }
    free(out);
    xl_close(b);
    size_t n;
    uint8_t *f = load(samples, "broken.xlsx", &n);
    const char *why = 0;
    check(!xl_open(f, n, &why, 0) && why, "half a file is refused");
}

/* --- at random, and damaged ----------------------------------------------------------- */

static unsigned seed = 1;
static unsigned rnd(unsigned n)
{
    seed = seed * 1103515245u + 12345u;
    return (seed >> 8) % n;
}

static const char *const TYPED[] = {
    "", "1", "2.5", "-7", "50%", "27/11/2026", "mot", "\xc5\x93<&>", "TRUE", "=A1+B2", "=SUM(A1:C9)", "=A1&B1",
    "=IF(B2>3,C3,D4)", "=AVERAGE(B:B)", "='Notes 2'!A1+D2", "=D4*2", "=1/0", "'9", "=MAX(A1:F20)-MIN(2:3)",
};

static void test_random(void)
{
    int saved = 0;
    for (int round = 0; round < 30; round++) {
        struct xl_book *b = open_sample(round % 3 == 2 ? "prefixed.xlsx" : "homework.xlsx");
        for (int i = 0; i < 120; i++) {
            int sh = (int)rnd((unsigned)b->nsheet), s, r, c;
            unsigned what = rnd(10);
            if (what == 0)
                xl_undo(b, &s, &r, &c);
            else if (what == 1)
                xl_redo(b, &s, &r, &c);
            else
                xl_set(b, sh, (int)rnd(16), (int)rnd(6), TYPED[rnd(sizeof(TYPED) / sizeof(*TYPED))]);
        }
        size_t len = 0;
        uint8_t *out = xl_save(b, &len, 0);       /* reads it back and compares */
        if (out) {
            saved++;
            char name[32];
            snprintf(name, sizeof(name), "random-%02d.xlsx", round);
            keep(name, out, len);
        }
        free(out);
        /* all undone, it is the file again */
        int s, r, c;
        if (b->nundo < 120) {
            while (xl_undo(b, &s, &r, &c)) {
            }
            out = xl_save(b, &len, 0);
            check(out != 0, "all undone saves");
            if (out && round % 3 != 2) {
                size_t olen;
                uint8_t *o = load(samples, "homework.xlsx", &olen);
                if (b->nundo == 0) {
                    check(same_part(o, olen, out, len, "xl/worksheets/sheet1.xml") == 1, "all undone: the sheet as it was");
                    check(same_part(o, olen, out, len, "xl/worksheets/sheet2.xml") == 1, "all undone: the other");
                }
                free(o);
            }
            free(out);
        }
        xl_close(b);
    }
    printf("random editing: 30 rounds of 120, %d saved\n", saved);
    check(saved == 30, "every one saves");
}

/* Damage inside the parts (zipped again, so the damage gets read), and damage to
 * the zip itself. Nothing may crash. */
static void test_damaged(void)
{
    size_t len;
    uint8_t *file = load(samples, "homework.xlsx", &len);
    struct zip z;
    zip_open(&z, file, len);
    int opened = 0, saved = 0, tried = 0;
    static const char *const bits[] = { "<", ">", "\"", "=", "/", "&", "9999999999", "r=\"A1\"", "<c>", "</row>", "<f t=\"shared\" si=\"0\"/>",
                                        "<f t=\"shared\" si=\"0\">A1048576</f>", "t=\"s\"", "-1", "ZZZ99", "<mergeCell ref=\"A1:XFD1048576\"/>" };
    for (int round = 0; round < 3000; round++) {
        uint8_t *copy;
        size_t clen;
        if (round % 3 == 0) {                   /* the zip's own bytes */
            copy = malloc(len);
            memcpy(copy, file, len);
            clen = len;
            for (unsigned i = 0, n = 1 + rnd(8); i < n; i++)
                copy[rnd((unsigned)len)] = (uint8_t)rnd(256);
        } else {
            const char *part = PARTS[2 + rnd(7)];
            size_t n;
            uint8_t *text = zip_read(&z, part, 1u << 26, &n);
            uint8_t *hurt = malloc(n + 256);
            memcpy(hurt, text, n);
            for (unsigned i = 0, k = 1 + rnd(3); i < k && n > 2; i++) {
                size_t where = rnd((unsigned)n);
                const char *bit = bits[rnd(sizeof(bits) / sizeof(*bits))];
                size_t m = strlen(bit);
                unsigned how = rnd(3);
                if (how == 0 && where + m < n) {
                    memcpy(hurt + where, bit, m);
                } else if (how == 1 && n + m < 100000) {
                    uint8_t *more = malloc(n + m);
                    memcpy(more, hurt, where);
                    memcpy(more + where, bit, m);
                    memcpy(more + where + m, hurt + where, n - where);
                    free(hurt);
                    hurt = more;
                    n += m;
                } else {
                    size_t cut = 1 + rnd(30);
                    if (where + cut < n) {
                        memmove(hurt + where, hurt + where + cut, n - where - cut);
                        n -= cut;
                    }
                }
            }
            struct zip_change ch = { part, hurt, n };
            copy = zip_write(&z, &ch, 1, &clen);
            free(hurt);
            free(text);
        }
        tried++;
        const char *why = 0;
        struct xl_book *b = xl_open(copy, clen, &why, 0);
        if (!b)
            continue;
        opened++;
        char out_text[200];
        for (int s = 0; s < b->nsheet; s++)
            for (int r = 0; r < 20; r++)
                for (int c = 0; c < 6; c++) {
                    xl_shown(b, xl_get(&b->sheet[s], r, c), out_text, sizeof(out_text));
                    xl_entry(b, xl_get(&b->sheet[s], r, c), out_text, sizeof(out_text));
                }
        for (int i = 0; i < 6; i++)
            xl_set(b, (int)rnd((unsigned)b->nsheet), (int)rnd(16), (int)rnd(6), TYPED[rnd(sizeof(TYPED) / sizeof(*TYPED))]);
        size_t slen = 0;
        uint8_t *out = xl_save(b, &slen, 0);
        saved += out != 0;
        free(out);
        xl_close(b);
    }
    printf("damaged copies: %d tried, %d opened, %d saved, none crashed\n", tried, opened, saved);
    free(file);
}

/* The screen: taps, drags, keys and the tool buttons at random, drawn each time. */
static void test_screen(void)
{
    static uint32_t pixels[720 * 1224];
    struct gfx_surface s = { pixels, 720, 1224, 720 };
    static const int keys[] = { KEY_ENTER, KEY_TAB, KEY_BACKSPACE, KEY_DELETE, KEY_LEFT, KEY_RIGHT, KEY_UP, KEY_DOWN,
                                KEY_HOME, KEY_END, KEY_PAGEUP, KEY_PAGEDOWN };
    static const char *const typed = "=+-*/():,ABCD0123456789.%abc \"'!SUM";
    long taps = 0;
    for (int round = 0; round < 12; round++) {
        struct xl_book *b = open_sample(round % 2 ? "prefixed.xlsx" : "homework.xlsx");
        static struct sheet_ui u;
        sheet_ui_init(&u, b);
        u.area = (struct gfx_rect){ 0, 96, 720, 1128 };
        for (int i = 0; i < 1500; i++) {
            unsigned what = rnd(20);
            if (what < 6) {
                struct gfx_rect r;
                int x = (int)rnd(720), y = u.area.y + (int)rnd((unsigned)u.area.h);
                if (what == 0 && u.typing)
                    r = sheet_ui_done_rect(&u), x = r.x + 5, y = r.y + 5;
                else if (what == 1 && (r = sheet_ui_tab_rect(&u, (int)rnd(2))).w)
                    x = r.x + 5, y = r.y + 5;
                sheet_ui_tap(&u, x, y);
                taps++;
            } else if (what == 6) {
                sheet_ui_drag_start(&u, (int)rnd(720), u.area.y + (int)rnd((unsigned)u.area.h));
                sheet_ui_drag(&u, (int)rnd(1600) - 800, (int)rnd(1600) - 800);
            } else if (what < 11) {
                sheet_ui_type(&u, (uint8_t)typed[rnd((unsigned)strlen(typed))]);
            } else if (what < 14) {
                sheet_ui_key(&u, keys[rnd(sizeof(keys) / sizeof(*keys))]);
            } else if (what == 14) {
                sheet_ui_sum(&u);
            } else if (what == 15) {
                sheet_ui_history(&u, (int)rnd(2));
            } else if (what == 16) {
                u.editing = rnd(4) != 0;
                u.keyboard = u.editing && rnd(2);
                if (!u.editing)
                    sheet_ui_cancel(&u);
                u.area.h = u.keyboard ? 520 : u.editing ? 948 : 1128;
            } else if (what == 17) {
                sheet_ui_commit(&u);
            } else if (what == 18) {
                sheet_ui_show(&u);
            } else if (what == 19 && !rnd(20)) {
                sheet_ui_cancel(&u);
            }
            sheet_ui_draw(&u, &s);
            u.message = 0;
        }
        if (!sheet_ui_commit(&u))
            sheet_ui_cancel(&u);
        size_t len = 0;
        uint8_t *out = xl_save(b, &len, 0);
        check(out != 0, "after the screen was hammered, it saves");
        free(out);
        xl_close(b);
    }
    printf("the screen: 18000 things done at random (%ld taps), none crashed\n", taps);

    /* tapping cells while writing a formula names them */
    struct xl_book *b = blank();
    static struct sheet_ui u;
    sheet_ui_init(&u, b);
    u.area = (struct gfx_rect){ 0, 96, 720, 1128 };
    u.editing = 1;
    set(b, "A1", "3");
    set(b, "A2", "4");
    u.row = 2;
    sheet_ui_type(&u, '=');
    struct gfx_rect r;
    sheet_ui_cell_rect(&u, 0, 0, &r);
    sheet_ui_tap(&u, r.x + 10, r.y + 10);
    sheet_ui_cell_rect(&u, 1, 0, &r);
    sheet_ui_tap(&u, r.x + 10, r.y + 10);       /* a second thought */
    sheet_ui_type(&u, '*');
    sheet_ui_cell_rect(&u, 0, 0, &r);
    sheet_ui_tap(&u, r.x + 10, r.y + 10);
    check(sheet_ui_dirty(&u), "half typed counts as a change");
    check(sheet_ui_commit(&u) == 1, "the pointed formula goes in");
    check_str(entry(b, "A3"), "=A2*A1", "made by tapping");
    check_str(shown(b, "A3"), "12", "and worked out");
    u.row = 3;
    u.col = 0;
    sheet_ui_sum(&u);
    sheet_ui_commit(&u);
    check_str(entry(b, "A4"), "=SUM(A1:A3)", "the SUM button");
    xl_close(b);
}

int main(int argc, char **argv)
{
    if (argc != 3)
        return 2;
    samples = argv[1];
    saved_dir = argv[2];
    test_formulas();
    test_formats();
    test_typing();
    test_sample("homework.xlsx");
    test_sample("prefixed.xlsx");
    test_implicit();
    test_random();
    test_damaged();
    test_screen();
    struct xl_book *b = blank();
    size_t len = 0;
    uint8_t *out = xl_save(b, &len, 0);
    check(out != 0, "a new workbook saves");
    if (out)
        keep("blank.xlsx", out, len);
    free(out);
    xl_close(b);
    printf("spreadsheets: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}

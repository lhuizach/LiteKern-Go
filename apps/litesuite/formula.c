/* Working formulas out (formula.h). No tree is built: the text is read and
 * worked out as it goes. A formula needing another cell's answer that isn't
 * there yet notes it and stops mattering; that cell is done first and this one
 * again, from a list rather than by calling itself, so a long chain of cells
 * can't run the stack out. */
#include "formula.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NEST_MAX 64
#define ARGS_MAX 255
#define STRING_MAX XL_TEXT_MAX
#define RANGE_CELLS_MAX 4000000         /* looked at in one whole pass */

enum { S_TODO, S_BUSY, S_DONE };

/* A value while working: strings are on the formula's scrap list. */
struct v {
    int type;
    double num;
    const char *str;
};

struct scrap {
    struct scrap *next;
    char text[];
};

struct need {
    struct xl_cell *c;
    int sheet;
};

struct fm {
    const struct xl_book *b;
    int sheet;                          /* the formula's own */
    const char *p;
    int nest;
    int cant;                           /* something here we don't do */
    int unknown;                        /* ... a function or a name */
    int circular;
    int nomem;
    int check;                          /* only looking at the writing */
    struct scrap *scraps;
    struct need *need;                  /* what has to be worked out first */
    int nneed, cap_need;
};

/* --- reading -------------------------------------------------------------------------- */

static int digit(int c) { return c >= '0' && c <= '9'; }
static int letter(int c) { return (c | 32) >= 'a' && (c | 32) <= 'z'; }
static int upper(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
static int name_char(int c) { return letter(c) || digit(c) || c == '_' || c == '.' || (c & 0x80); }

static void spaces(struct fm *f)
{
    while (*f->p == ' ' || *f->p == '\n' || *f->p == '\r' || *f->p == '\t')
        f->p++;
}

/* One end of a reference at p: $A$1, or (with half) only a column or a row.
 * Returns how many bytes, or 0. col or row is -1 when it isn't said. */
static int ref_end(const char *p, int *row, int *col, int *row_fixed, int *col_fixed)
{
    const char *s = p;
    int c = 0, nc = 0;
    long r = 0;
    int nr = 0, cf = 0, rf = 0;
    if (*s == '$')
        cf = 1, s++;
    while (letter((unsigned char)*s) && nc < 4) {
        c = c * 26 + upper(*s) - 'A' + 1;
        nc++, s++;
    }
    if (!nc && cf)
        rf = 1, cf = 0;                 /* "$5": the $ was the row's */
    else if (*s == '$')
        rf = 1, s++;
    while (digit((unsigned char)*s) && nr < 8) {
        r = r * 10 + *s - '0';
        nr++, s++;
    }
    if ((!nc && !nr) || nc > 3 || (nc && c > XL_MAX_COLS) || (nr && (r < 1 || r > XL_MAX_ROWS)))
        return 0;
    if (rf && !nr)
        return 0;
    if (name_char((unsigned char)*s) || *s == '(' || *s == '!')
        return 0;                       /* it was a name: LOG10(, A1x, Sheet1! */
    *col = nc ? c - 1 : -1;
    *row = nr ? (int)r - 1 : -1;
    *row_fixed = rf;
    *col_fixed = cf;
    return (int)(s - p);
}

struct ref {
    int sheet, r0, c0, r1, c1;
    int range;
};

/* A reference at f->p (after any sheet name). 1 if one was there. */
static int read_ref(struct fm *f, int sheet, struct ref *out)
{
    int r0, c0, r1, c1, x;
    int n = ref_end(f->p, &r0, &c0, &x, &x);
    if (!n)
        return 0;
    if (f->p[n] == ':') {
        int m = ref_end(f->p + n + 1, &r1, &c1, &x, &x);
        if (!m || (r0 < 0) != (r1 < 0) || (c0 < 0) != (c1 < 0))
            return 0;
        f->p += n + 1 + m;
        out->range = 1;
    } else {
        if (r0 < 0 || c0 < 0)
            return 0;
        f->p += n;
        r1 = r0, c1 = c0;
        out->range = 0;
    }
    if (r0 < 0)                         /* A:C, whole columns */
        r0 = 0, r1 = XL_MAX_ROWS - 1;
    if (c0 < 0)                         /* 2:5, whole rows */
        c0 = 0, c1 = XL_MAX_COLS - 1;
    out->sheet = sheet;
    out->r0 = r0 < r1 ? r0 : r1;
    out->r1 = r0 < r1 ? r1 : r0;
    out->c0 = c0 < c1 ? c0 : c1;
    out->c1 = c0 < c1 ? c1 : c0;
    return 1;
}

static int same_name(const char *a, const char *b, size_t n)
{
    if (strlen(a) != n)
        return 0;
    for (size_t i = 0; i < n; i++)
        if (upper((unsigned char)a[i]) != upper((unsigned char)b[i]))
            return 0;
    return 1;
}

static int sheet_named(const struct xl_book *b, const char *name, size_t n)
{
    for (int i = 0; i < b->nsheet; i++)
        if (same_name(b->sheet[i].name, name, n))
            return i;
    return -1;
}

/* "Sheet2!" or "'My sheet'!" at f->p: its number, -1 if there's no such thing
 * written, -2 if it names a sheet that isn't here. */
static int read_sheet(struct fm *f)
{
    const char *s = f->p;
    if (*s == '\'') {
        char name[128];
        int n = 0;
        for (s++; *s; s++) {
            if (*s == '\'' && s[1] == '\'')
                s++;
            else if (*s == '\'')
                break;
            if (n < (int)sizeof(name))
                name[n++] = *s;
        }
        if (*s != '\'' || s[1] != '!')
            return -2;
        f->p = s + 2;
        int i = sheet_named(f->b, name, (size_t)n);
        return i < 0 ? -2 : i;
    }
    while (name_char((unsigned char)*s))
        s++;
    if (*s != '!' || s == f->p)
        return -1;
    int i = sheet_named(f->b, f->p, (size_t)(s - f->p));
    f->p = s + 1;
    return i < 0 ? -2 : i;
}

/* --- values --------------------------------------------------------------------------- */

static struct v num(double d)
{
    struct v v = { XL_NUMBER, d, 0 };
    if (!isfinite(d))
        v = (struct v){ XL_ERROR, 0, "#NUM!" };
    return v;
}

static struct v boolean(int b) { return (struct v){ XL_BOOL, !!b, 0 }; }
static struct v error(const char *e) { return (struct v){ XL_ERROR, 0, e }; }

static char *scrap(struct fm *f, size_t n)
{
    struct scrap *s = malloc(sizeof(*s) + n + 1);
    if (!s) {
        f->nomem = 1;
        return 0;
    }
    s->next = f->scraps;
    f->scraps = s;
    s->text[0] = 0;
    return s->text;
}

/* Text that reads as a plain number. */
static int number_in(const char *s, double *out)
{
    while (*s == ' ')
        s++;
    if (!(digit((unsigned char)*s) || *s == '-' || *s == '+' || *s == '.'))
        return 0;
    char *end;
    double d = strtod(s, &end);
    if (end == s || !isfinite(d) || strpbrk(s, "xXnN"))
        return 0;
    int percent = *end == '%';
    if (percent)
        end++;
    while (*end == ' ')
        end++;
    if (*end)
        return 0;
    *out = percent ? d / 100 : d;
    return 1;
}

/* As a number: 1, or 0 with *v made the error to pass on. */
static int to_number(struct v *v, double *out)
{
    if (v->type == XL_ERROR)
        return 0;
    if (v->type == XL_STRING) {
        if (number_in(v->str, out))
            return 1;
        *v = error("#VALUE!");
        return 0;
    }
    *out = v->type == XL_EMPTY ? 0 : v->num;
    return 1;
}

static const char *to_text(struct v v, char *room, size_t n)
{
    if (v.type == XL_STRING || v.type == XL_ERROR)
        return v.str;
    if (v.type == XL_BOOL)
        return v.num ? "TRUE" : "FALSE";
    if (v.type == XL_EMPTY)
        return "";
    snprintf(room, n, "%.15g", v.num);
    return room;
}

/* --- other cells ---------------------------------------------------------------------- */

static void need(struct fm *f, struct xl_cell *c, int sheet)
{
    if (f->nneed == f->cap_need) {
        int cap = f->cap_need * 2 + 64;
        struct need *n = realloc(f->need, (size_t)cap * sizeof(*n));
        if (!n) {
            f->nomem = 1;
            return;
        }
        f->need = n;
        f->cap_need = cap;
    }
    f->need[f->nneed++] = (struct need){ c, sheet };
}

static struct v cell_value(struct fm *f, struct xl_cell *c, int sheet)
{
    if (!c)
        return (struct v){ XL_EMPTY, 0, 0 };
    if (c->now.formula && c->state != S_DONE) {
        if (c->state == S_BUSY)
            f->circular = 1;
        else
            need(f, c, sheet);
        return num(0);
    }
    const struct xl_value *x = &c->now.value;
    if (x->type == XL_STRING || x->type == XL_ERROR)
        return (struct v){ x->type, 0, x->str ? x->str : "" };
    return (struct v){ x->type, x->num, 0 };
}

/* --- functions ------------------------------------------------------------------------ */

enum func { F_SUM, F_AVERAGE, F_MIN, F_MAX, F_COUNT, F_COUNTA, F_IF, F_AND, F_OR, F_NOT, F_ROUND, F_ABS, F_INT,
            F_SQRT, F_COUNT_OF };

static const struct { const char *name; int least, most; } funcs[F_COUNT_OF] = {
    [F_SUM] = { "SUM", 1, ARGS_MAX }, [F_AVERAGE] = { "AVERAGE", 1, ARGS_MAX }, [F_MIN] = { "MIN", 1, ARGS_MAX },
    [F_MAX] = { "MAX", 1, ARGS_MAX }, [F_COUNT] = { "COUNT", 1, ARGS_MAX }, [F_COUNTA] = { "COUNTA", 1, ARGS_MAX },
    [F_IF] = { "IF", 2, 3 }, [F_AND] = { "AND", 1, ARGS_MAX }, [F_OR] = { "OR", 1, ARGS_MAX }, [F_NOT] = { "NOT", 1, 1 },
    [F_ROUND] = { "ROUND", 2, 2 }, [F_ABS] = { "ABS", 1, 1 }, [F_INT] = { "INT", 1, 1 }, [F_SQRT] = { "SQRT", 1, 1 },
};

/* What SUM and its kind gather. */
struct sum {
    double total, low, high;
    long numbers, filled;
    int all, any;                       /* AND, OR */
    int truths;
    const char *bad;                    /* the first error met */
};

static void gather(struct sum *s, struct v v, int direct)
{
    if (v.type == XL_EMPTY)
        return;
    s->filled++;
    if (v.type == XL_ERROR) {
        if (!s->bad)
            s->bad = v.str;
        return;
    }
    double d = v.num;
    if (v.type == XL_BOOL || v.type == XL_NUMBER) {
        s->truths++;
        s->all &= d != 0;
        s->any |= d != 0;
    }
    /* in a range, words and TRUE don't count as numbers; written in, they may */
    if (v.type != XL_NUMBER) {
        if (!direct)
            return;
        if (v.type == XL_STRING && !number_in(v.str, &d))
            return;
    }
    if (!s->numbers || d < s->low)
        s->low = d;
    if (!s->numbers || d > s->high)
        s->high = d;
    s->total += d;
    s->numbers++;
}

static void gather_range(struct fm *f, struct sum *s, const struct ref *r)
{
    const struct xl_sheet *sh = &f->b->sheet[r->sheet];
    int lo = 0, hi = sh->nrow;
    while (lo < hi) {                   /* the first row of the range */
        int mid = (lo + hi) / 2;
        if (sh->row[mid].row < r->r0)
            lo = mid + 1;
        else
            hi = mid;
    }
    long looked = 0;
    for (int i = lo; i < sh->nrow && sh->row[i].row <= r->r1; i++)
        for (int k = 0; k < sh->row[i].n; k++) {
            struct xl_cell *c = sh->row[i].cell[k];
            if (c->col < r->c0 || c->col > r->c1)
                continue;
            if (++looked > RANGE_CELLS_MAX) {
                f->cant = 1;
                return;
            }
            gather(s, cell_value(f, c, r->sheet), 0);
        }
}

static struct v expression(struct fm *f, int live);

static int eat(struct fm *f, char c)
{
    spaces(f);
    if (*f->p != c)
        return 0;
    f->p++;
    return 1;
}

/* One argument: a range, into `r` (returns 1), or a value into *v. */
static int argument(struct fm *f, int live, struct v *v, struct ref *r)
{
    spaces(f);
    if (*f->p == ',' || *f->p == ')') {
        *v = (struct v){ XL_EMPTY, 0, 0 };
        return 0;
    }
    const char *start = f->p;
    int sheet = read_sheet(f);
    if (sheet != -2 && read_ref(f, sheet < 0 ? f->sheet : sheet, r)) {
        spaces(f);
        if (*f->p == ',' || *f->p == ')')
            return 1;                   /* the whole argument */
    }
    f->p = start;
    *v = expression(f, live);
    return 0;
}

static struct v call(struct fm *f, enum func which, int live)
{
    struct sum s = { .all = 1 };
    struct v arg[3] = { { 0 }, { 0 }, { 0 } };
    int n = 0;
    int chosen = -1;                    /* IF's branch; -1: not known, work out neither */
    if (!eat(f, ')')) {
        do {
            struct v v = { XL_EMPTY, 0, 0 };
            struct ref r = { 0 };
            int now = live;
            if (which == F_IF && n > 0)
                now = live && chosen == n;
            if (which != F_IF && which <= F_OR) {       /* the ones that take ranges */
                int bare = argument(f, now, &v, &r);
                if (now && bare) {
                    if (r.range) {
                        gather_range(f, &s, &r);
                    } else {
                        struct xl_cell *c = xl_get(&f->b->sheet[r.sheet], r.r0, r.c0);
                        gather(&s, cell_value(f, c, r.sheet), 0);
                    }
                } else if (now) {
                    gather(&s, v, 1);
                }
            } else {
                int waiting = f->nneed;
                v = expression(f, now);
                if (n < 3)
                    arg[n] = v;
                if (which == F_IF && !n && live) {
                    double d;
                    if (f->nneed == waiting && !f->nneed && to_number(&arg[0], &d))
                        chosen = d != 0 ? 1 : 2;
                }
            }
            if (++n > ARGS_MAX)
                break;
        } while (!f->cant && eat(f, ','));
        if (!eat(f, ')'))
            f->cant = 1;
    }
    if (n < funcs[which].least || n > funcs[which].most)
        f->cant = 1;
    if (!live || f->cant)
        return num(0);
    if (s.bad && which != F_COUNT && which != F_COUNTA)
        return error(s.bad);
    double a, b;
    switch (which) {
    case F_SUM:     return num(s.total);
    case F_AVERAGE: return s.numbers ? num(s.total / (double)s.numbers) : error("#DIV/0!");
    case F_MIN:     return num(s.numbers ? s.low : 0);
    case F_MAX:     return num(s.numbers ? s.high : 0);
    case F_COUNT:   return num((double)s.numbers);
    case F_COUNTA:  return num((double)s.filled);
    case F_AND:     return s.truths ? boolean(s.all) : error("#VALUE!");
    case F_OR:      return s.truths ? boolean(s.any) : error("#VALUE!");
    case F_IF:
        if (chosen < 0)
            return arg[0].type == XL_ERROR ? arg[0] : num(0);
        if (chosen == 2 && n < 3)
            return boolean(0);
        return arg[chosen].type == XL_EMPTY ? num(0) : arg[chosen];
    case F_NOT:
        return to_number(&arg[0], &a) ? boolean(a == 0) : arg[0];
    case F_ABS:
        return to_number(&arg[0], &a) ? num(fabs(a)) : arg[0];
    case F_INT:
        return to_number(&arg[0], &a) ? num(floor(a)) : arg[0];
    case F_SQRT:
        return !to_number(&arg[0], &a) ? arg[0] : a < 0 ? error("#NUM!") : num(sqrt(a));
    case F_ROUND: {
        if (!to_number(&arg[0], &a))
            return arg[0];
        if (!to_number(&arg[1], &b))
            return arg[1];
        double by = pow(10, floor(b < -300 ? -300 : b > 300 ? 300 : b));
        double x = fabs(a) * by;
        if (!isfinite(x))
            return num(a);
        /* a hair up, so 1.005 (really 1.00499999...) rounds as it reads */
        x = floor(x + 0.5 + x * 1e-15) / by;
        return num(a < 0 ? -x : x);
    }
    default:
        break;
    }
    return num(0);
}

/* --- the grammar ---------------------------------------------------------------------- */

static struct v primary(struct fm *f, int live)
{
    spaces(f);
    char c = *f->p;
    if (c == '(') {
        f->p++;
        struct v v = expression(f, live);
        if (!eat(f, ')'))
            f->cant = 1;
        return v;
    }
    if (c == '"') {
        const char *from = ++f->p;
        size_t n = 0;
        for (; *f->p; f->p++, n++) {
            if (*f->p == '"' && f->p[1] != '"')
                break;
            if (*f->p == '"')
                f->p++;
        }
        if (*f->p != '"') {
            f->cant = 1;
            return num(0);
        }
        f->p++;
        if (!live)
            return num(0);
        char *t = n <= STRING_MAX ? scrap(f, n) : 0;
        if (!t)
            return error("#VALUE!");
        size_t k = 0;
        for (const char *s = from; k < n; s++) {
            t[k++] = *s;
            if (*s == '"')
                s++;
        }
        t[k] = 0;
        return (struct v){ XL_STRING, 0, t };
    }
    if (c == '#') {
        static const char *const errors[] = { "#DIV/0!", "#N/A", "#NAME?", "#NULL!", "#NUM!", "#REF!", "#VALUE!" };
        for (unsigned i = 0; i < sizeof(errors) / sizeof(*errors); i++)
            if (!strncmp(f->p, errors[i], strlen(errors[i]))) {
                f->p += strlen(errors[i]);
                return error(errors[i]);
            }
        f->cant = 1;
        return num(0);
    }
    int sheet = read_sheet(f);
    if (sheet == -2) {
        f->cant = f->unknown = 1;
        return num(0);
    }
    struct ref r;
    if (read_ref(f, sheet < 0 ? f->sheet : sheet, &r)) {
        if (r.range) {                  /* a range where one value is wanted */
            f->cant = 1;
            return num(0);
        }
        if (!live)
            return num(0);
        return cell_value(f, xl_get(&f->b->sheet[r.sheet], r.r0, r.c0), r.sheet);
    }
    if (sheet >= 0) {
        f->cant = 1;
        return num(0);
    }
    if (digit((unsigned char)c) || c == '.') {
        const char *s = f->p;
        while (digit((unsigned char)*s) || *s == '.')
            s++;
        if ((*s == 'e' || *s == 'E') && (digit((unsigned char)s[1]) ||
                                         ((s[1] == '+' || s[1] == '-') && digit((unsigned char)s[2])))) {
            for (s += 2; digit((unsigned char)*s); s++) {
            }
        }
        char text[64], *end;
        if (s - f->p >= (int)sizeof(text)) {
            f->cant = 1;
            return num(0);
        }
        memcpy(text, f->p, (size_t)(s - f->p));
        text[s - f->p] = 0;
        double d = strtod(text, &end);
        if (*end || end == text) {
            f->cant = 1;
            return num(0);
        }
        f->p = s;
        return num(d);
    }
    if (letter((unsigned char)c) || c == '_') {
        const char *s = f->p;
        while (name_char((unsigned char)*s))
            s++;
        size_t n = (size_t)(s - f->p);
        if (*s == '(') {
            for (int i = 0; i < F_COUNT_OF; i++)
                if (same_name(funcs[i].name, f->p, n)) {
                    f->p = s + 1;
                    if (++f->nest > NEST_MAX) {
                        f->cant = 1;
                        return num(0);
                    }
                    struct v v = call(f, (enum func)i, live);
                    f->nest--;
                    return v;
                }
        } else if (same_name("TRUE", f->p, n) || same_name("FALSE", f->p, n)) {
            int t = n == 4;
            f->p = s;
            return boolean(t);
        }
        f->cant = f->unknown = 1;       /* another function, or a name */
        return num(0);
    }
    f->cant = 1;
    return num(0);
}

static struct v unary(struct fm *f, int live)
{
    int minus = 0, signs = 0;
    for (;;) {
        if (eat(f, '-'))
            minus ^= 1;
        else if (!eat(f, '+'))
            break;
        signs = 1;
    }
    struct v v = primary(f, live);
    while (eat(f, '%')) {
        double d;
        if (to_number(&v, &d))
            v = num(d / 100);
    }
    if (signs) {
        double d;
        if (to_number(&v, &d))
            v = num(minus ? -d : d);
    }
    return v;
}

static struct v arith(struct v a, struct v b, char op)
{
    double x, y;
    if (!to_number(&a, &x))
        return a;
    if (!to_number(&b, &y))
        return b;
    switch (op) {
    case '+': return num(x + y);
    case '-': return num(x - y);
    case '*': return num(x * y);
    case '/': return y == 0 ? error("#DIV/0!") : num(x / y);
    default:  return x == 0 && y == 0 ? error("#NUM!") : x == 0 && y < 0 ? error("#DIV/0!") : num(pow(x, y));
    }
}

static struct v power(struct fm *f, int live)
{
    struct v v = unary(f, live);
    while (!f->cant && eat(f, '^')) {
        struct v w = unary(f, live);
        v = arith(v, w, '^');
    }
    return v;
}

static struct v product(struct fm *f, int live)
{
    struct v v = power(f, live);
    for (;;) {
        spaces(f);
        char op = *f->p;
        if (f->cant || (op != '*' && op != '/'))
            return v;
        f->p++;
        struct v w = power(f, live);
        v = arith(v, w, op);
    }
}

static struct v addition(struct fm *f, int live)
{
    struct v v = product(f, live);
    for (;;) {
        spaces(f);
        char op = *f->p;
        if (f->cant || (op != '+' && op != '-'))
            return v;
        f->p++;
        struct v w = product(f, live);
        v = arith(v, w, op);
    }
}

static struct v joined(struct fm *f, int live)
{
    struct v v = addition(f, live);
    while (!f->cant && eat(f, '&')) {
        struct v w = addition(f, live);
        if (!live || v.type == XL_ERROR)
            continue;
        if (w.type == XL_ERROR) {
            v = w;
            continue;
        }
        char ra[40], rb[40];
        const char *a = to_text(v, ra, sizeof(ra)), *b = to_text(w, rb, sizeof(rb));
        size_t na = strlen(a), nb = strlen(b);
        char *t = na + nb <= STRING_MAX ? scrap(f, na + nb) : 0;
        if (!t) {
            v = error("#VALUE!");
            continue;
        }
        memcpy(t, a, na);
        memcpy(t + na, b, nb + 1);
        v = (struct v){ XL_STRING, 0, t };
    }
    return v;
}

/* Numbers come before text, text before TRUE and FALSE; words ignore capitals.
 * An empty cell is whatever the other side is. */
static int compare(struct v a, struct v b)
{
    if (a.type == XL_EMPTY)
        a = b.type == XL_STRING ? (struct v){ XL_STRING, 0, "" } : (struct v){ b.type == XL_BOOL ? XL_BOOL : XL_NUMBER, 0, 0 };
    if (b.type == XL_EMPTY)
        b = a.type == XL_STRING ? (struct v){ XL_STRING, 0, "" } : (struct v){ a.type == XL_BOOL ? XL_BOOL : XL_NUMBER, 0, 0 };
    if (a.type != b.type) {
        int ra = a.type == XL_NUMBER ? 0 : a.type == XL_STRING ? 1 : 2;
        int rb = b.type == XL_NUMBER ? 0 : b.type == XL_STRING ? 1 : 2;
        return ra - rb;
    }
    if (a.type == XL_STRING) {
        for (const char *x = a.str, *y = b.str;; x++, y++) {
            int cx = upper((unsigned char)*x), cy = upper((unsigned char)*y);
            if (cx != cy || !cx)
                return cx - cy;
        }
    }
    return a.num < b.num ? -1 : a.num > b.num;
}

static struct v expression(struct fm *f, int live)
{
    if (++f->nest > NEST_MAX) {
        f->cant = 1;
        f->nest--;
        return num(0);
    }
    struct v v = joined(f, live);
    for (;;) {
        spaces(f);
        const char *p = f->p;
        int op = *p == '=' ? 1 : *p == '<' && p[1] == '>' ? 2 : *p == '<' && p[1] == '=' ? 3
               : *p == '>' && p[1] == '=' ? 4 : *p == '<' ? 5 : *p == '>' ? 6 : 0;
        if (f->cant || !op)
            break;
        f->p += op >= 2 && op <= 4 ? 2 : 1;
        struct v w = joined(f, live);
        if (v.type == XL_ERROR)
            continue;
        if (w.type == XL_ERROR) {
            v = w;
            continue;
        }
        int d = compare(v, w);
        v = boolean(op == 1 ? !d : op == 2 ? d != 0 : op == 3 ? d <= 0 : op == 4 ? d >= 0 : op == 5 ? d < 0 : d > 0);
    }
    f->nest--;
    return v;
}

static struct v run(struct fm *f, const char *text, int live)
{
    f->p = text;
    f->nest = f->cant = f->unknown = f->circular = f->nneed = 0;
    struct v v = expression(f, live);
    spaces(f);
    if (*f->p)
        f->cant = 1;
    return v;
}

static void clear_scraps(struct fm *f)
{
    while (f->scraps) {
        struct scrap *n = f->scraps->next;
        free(f->scraps);
        f->scraps = n;
    }
}

/* --- the outside ---------------------------------------------------------------------- */

enum fm_check fm_check(const struct xl_book *b, const char *text)
{
    struct fm f = { .b = b };
    run(&f, text, 0);
    clear_scraps(&f);
    free(f.need);
    return f.unknown ? FM_UNKNOWN : f.cant ? FM_BAD : FM_OK;
}

struct todo {
    struct need *v;
    int n, cap;
};

static int push(struct todo *t, struct need x)
{
    if (t->n == t->cap) {
        int cap = t->cap * 2 + 256;
        struct need *v = realloc(t->v, (size_t)cap * sizeof(*v));
        if (!v)
            return -1;
        t->v = v;
        t->cap = cap;
    }
    t->v[t->n++] = x;
    return 0;
}

/* The formula at the top of the list is worked out, or what it's waiting for is
 * put above it. A cell waiting is "busy"; one that meets a busy cell is in a
 * ring. */
int fm_all(struct xl_book *b, void (*done)(struct xl_cell *c, struct xl_value *answer, int circular),
           void (*busy)(void))
{
    for (int s = 0; s < b->nsheet; s++)
        for (int i = 0; i < b->sheet[s].nrow; i++)
            for (int k = 0; k < b->sheet[s].row[i].n; k++)
                b->sheet[s].row[i].cell[k]->state = S_TODO;
    struct fm f = { .b = b };
    struct todo t = { 0, 0, 0 };
    unsigned long steps = 0;
    long budget = (long)b->cells * 4 + 100000;      /* a bound on cells put on the list */
    int failed = 0;
    for (int s = 0; s < b->nsheet && !failed; s++)
        for (int i = 0; i < b->sheet[s].nrow && !failed; i++)
            for (int k = 0; k < b->sheet[s].row[i].n && !failed; k++) {
                struct xl_cell *first = b->sheet[s].row[i].cell[k];
                if (!first->now.formula || first->state == S_DONE)
                    continue;
                t.n = 0;
                failed = push(&t, (struct need){ first, s });
                while (t.n && !failed) {
                    struct need top = t.v[t.n - 1];
                    if (top.c->state == S_DONE) {
                        t.n--;
                        continue;
                    }
                    if (busy && !(++steps & 255))
                        busy();
                    top.c->state = S_BUSY;
                    f.sheet = top.sheet;
                    struct v v = run(&f, top.c->now.formula, !(top.c->flags & XL_LOCKED));
                    if (f.nomem) {
                        failed = -1;
                    } else if (f.nneed && !f.cant && !f.circular && budget > 0) {
                        budget -= f.nneed;
                        for (int q = f.nneed - 1; q >= 0 && !failed; q--)
                            failed = push(&t, f.need[q]);
                    } else {
                        struct xl_value out = { 0 };
                        int cant = f.cant || f.circular || f.nneed || (top.c->flags & XL_LOCKED);
                        if (!cant) {
                            out.type = (uint8_t)(v.type == XL_EMPTY ? XL_NUMBER : v.type);
                            out.num = v.type == XL_EMPTY ? 0 : v.num;
                            if (v.type == XL_STRING || v.type == XL_ERROR)
                                if (!(out.str = strdup(v.str)))
                                    failed = -1;
                        }
                        if (!failed)
                            done(top.c, cant ? 0 : &out, f.circular);
                        top.c->state = S_DONE;
                        t.n--;
                    }
                    clear_scraps(&f);
                }
            }
    clear_scraps(&f);
    free(f.need);
    free(t.v);
    return failed ? -1 : 0;
}

char *fm_shift(const char *text, int rows, int cols)
{
    size_t len = strlen(text), cap = len * 2 + 64, n = 0;
    char *out = malloc(cap);
    const char *p = text;
    while (out && *p) {
        if (n + 64 > cap) {
            char *more = realloc(out, cap *= 2);
            if (!more)
                free(out);
            out = more;
            continue;
        }
        if (*p == '"' || *p == '\'') {          /* text, and sheets' names, stay */
            char q = *p;
            do {
                if (n + 64 > cap) {
                    char *more = realloc(out, cap *= 2);
                    if (!more) {
                        free(out);
                        return 0;
                    }
                    out = more;
                }
                out[n++] = *p++;
            } while (*p && *p != q);
            if (*p)
                out[n++] = *p++;
            continue;
        }
        int r, c, rf, cf;
        int starts = p == text || !name_char((unsigned char)p[-1]);
        int m = starts && (letter((unsigned char)*p) || *p == '$' || digit((unsigned char)*p))
                    ? ref_end(p, &r, &c, &rf, &cf) : 0;
        /* a lone column or row is only a reference beside a ':' */
        if (m && (r < 0 || c < 0) && !(p[m] == ':' || (p > text && p[-1] == ':')))
            m = 0;
        if (m) {
            int nr = r < 0 || rf ? r : r + rows, nc = c < 0 || cf ? c : c + cols;
            if ((r >= 0 && (nr < 0 || nr >= XL_MAX_ROWS)) || (c >= 0 && (nc < 0 || nc >= XL_MAX_COLS))) {
                n += (size_t)snprintf(out + n, cap - n, "#REF!");
            } else {
                if (c >= 0) {
                    char name[8];
                    xl_column_name(nc, name);
                    n += (size_t)snprintf(out + n, cap - n, "%s%s", cf ? "$" : "", name);
                }
                if (r >= 0)
                    n += (size_t)snprintf(out + n, cap - n, "%s%d", rf ? "$" : "", nr + 1);
            }
            p += m;
            continue;
        }
        /* the rest of a word or number, whole, so its inside isn't read as one */
        if (name_char((unsigned char)*p)) {
            while (name_char((unsigned char)*p)) {
                if (n + 64 > cap) {
                    char *more = realloc(out, cap *= 2);
                    if (!more) {
                        free(out);
                        return 0;
                    }
                    out = more;
                }
                out[n++] = *p++;
            }
            continue;
        }
        out[n++] = *p++;
    }
    if (out)
        out[n] = 0;
    return out;
}

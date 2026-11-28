/* Number formats (xlfmt.h). */
#include "xlfmt.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *xlfmt_builtin(int id)
{
    switch (id) {
    case 1:  return "0";
    case 2:  return "0.00";
    case 3:  return "#,##0";
    case 4:  return "#,##0.00";
    case 5:  case 6:   return "\xc2\xa3#,##0";          /* money: the phone is British */
    case 7:  case 8:   return "\xc2\xa3#,##0.00";
    case 9:  return "0%";
    case 10: return "0.00%";
    case 11: return "0.00E+00";
    case 14: return "dd/mm/yyyy";
    case 15: return "d-mmm-yy";
    case 16: return "d-mmm";
    case 17: return "mmm-yy";
    case 18: return "h:mm AM/PM";
    case 19: return "h:mm:ss AM/PM";
    case 20: return "h:mm";
    case 21: return "h:mm:ss";
    case 22: return "dd/mm/yyyy h:mm";
    case 37: case 38:  return "#,##0;(#,##0)";
    case 39: case 40:  return "#,##0.00;(#,##0.00)";
    case 41: return "#,##0";
    case 42: return "\xc2\xa3#,##0";
    case 43: return "#,##0.00";
    case 44: return "\xc2\xa3#,##0.00";
    case 45: return "mm:ss";
    case 46: return "h:mm:ss";
    case 47: return "mm:ss";
    case 48: return "0.0E+00";
    case 49: return "@";
    default: return 0;
    }
}

static int low(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

/* The letters that are the format's own, not words to be shown. */
enum xlfmt_kind xlfmt_kind(const char *code)
{
    if (!code)
        return XLFMT_NUMBER;
    int date = 0, time = 0, digits = 0, percent = 0, at = 0;
    for (const char *p = code; *p && *p != ';'; p++) {
        if (*p == '"') {
            while (p[1] && p[1] != '"')
                p++;
            if (p[1])
                p++;
        } else if (*p == '\\' || *p == '_' || *p == '*') {
            if (p[1])
                p++;
        } else if (*p == '[') {
            if (low((unsigned char)p[1]) == 'h' || low((unsigned char)p[1]) == 's')
                time = 1;
            while (p[1] && *p != ']')
                p++;
        } else if (!strncmp(p, "General", 7)) {
            p += 6;
        } else {
            int c = low((unsigned char)*p);
            date |= c == 'y' || c == 'd';
            time |= c == 'h' || c == 's';
            if (c == 'm')
                date |= 2;
            digits |= c == '0' || c == '#' || c == '?';
            percent |= c == '%';
            at |= c == '@';
            if ((c == 'e') && (p[1] == '+' || p[1] == '-'))
                p++;
        }
    }
    if (!digits && (date & 1))
        return XLFMT_DATE;
    if (!digits && time)
        return XLFMT_TIME;
    if (!digits && date)
        return XLFMT_DATE;              /* only months */
    if (percent)
        return XLFMT_PERCENT;
    return at && !digits ? XLFMT_TEXT : XLFMT_NUMBER;
}

void xlfmt_plain(double v, int digits, char *out, int room)
{
    if (v == 0) {
        snprintf(out, (size_t)room, "0");
    } else if (v == floor(v) && fabs(v) < 1e15) {
        snprintf(out, (size_t)room, "%.0f", v);
    } else {
        snprintf(out, (size_t)room, "%.*g", digits, v);
        char *e = strchr(out, 'e');
        if (e)
            *e = 'E';
    }
}

/* --- dates ---------------------------------------------------------------------------- */

/* Days since 1 January 1970, and back (Howard Hinnant's way). */
static long days_of(int y, int m, int d)
{
    y -= m <= 2;
    long era = (y >= 0 ? y : y - 399) / 400;
    long yoe = y - era * 400;
    long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}

static void day_of(long z, int *y, int *m, int *d)
{
    z += 719468;
    long era = (z >= 0 ? z : z - 146096) / 146097;
    long doe = z - era * 146097;
    long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    long mp = (5 * doy + 2) / 153;
    *d = (int)(doy - (153 * mp + 2) / 5 + 1);
    *m = (int)(mp < 10 ? mp + 3 : mp - 9);
    *y = (int)(yoe + era * 400 + (*m <= 2));
}

double xlfmt_date(int year, int month, int day, int date1904)
{
    if (year < 1900 || year > 9999 || month < 1 || month > 12 || day < 1 || day > 31)
        return -1;
    long days = days_of(year, month, day);
    int y, m, d;
    day_of(days, &y, &m, &d);
    if (y != year || m != month || d != day)
        return -1;
    if (date1904) {
        long n = days - days_of(1904, 1, 1);
        return n < 0 ? -1 : (double)n;
    }
    long n = days - days_of(1899, 12, 30);
    return (double)(n < 61 ? n - 1 : n);        /* Excel believes in 29 February 1900 */
}

struct when {
    int year, month, day, weekday, hour, minute, second;
    long hours;                                 /* altogether, for [h] */
};

static int when_of(double v, int date1904, struct when *w)
{
    if (v < 0 || v >= 2958466)
        return -1;
    long whole = (long)floor(v);
    long secs = (long)floor((v - (double)whole) * 86400 + 0.5);
    if (secs >= 86400)
        secs -= 86400, whole++;
    long base = date1904 ? days_of(1904, 1, 1) : days_of(1899, 12, whole < 60 ? 31 : 30);
    day_of(base + whole, &w->year, &w->month, &w->day);
    w->weekday = (int)(((base + whole) % 7 + 11) % 7);          /* 0: Sunday */
    if (!date1904 && whole == 60)
        w->year = 1900, w->month = 2, w->day = 29;
    w->hour = (int)(secs / 3600);
    w->minute = (int)(secs / 60 % 60);
    w->second = (int)(secs % 60);
    w->hours = whole * 24 + w->hour;
    return 0;
}

struct to {
    char *v;
    int n, room;
};

static void add_n(struct to *t, const char *s, int n)
{
    /* whole characters only */
    if (t->n + n < t->room) {
        memcpy(t->v + t->n, s, (size_t)n);
        t->n += n;
        t->v[t->n] = 0;
    }
}

static void add(struct to *t, const char *s) { add_n(t, s, (int)strlen(s)); }

static void add_num(struct to *t, long v, int width)
{
    char s[32];
    snprintf(s, sizeof(s), "%0*ld", width, v);
    add(t, s);
}

static int utf8_len(const char *p)
{
    int n = 1;
    while (((unsigned char)p[n] & 0xc0) == 0x80)
        n++;
    return n;
}

static void format_when(const char *code, const struct when *w, struct to *t)
{
    static const char *const months[] = { "January", "February", "March", "April", "May", "June", "July",
                                          "August", "September", "October", "November", "December" };
    static const char *const days[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday",
                                        "Saturday" };
    int half = 0;
    for (const char *p = code; *p && *p != ';'; p++)
        if (!strncmp(p, "AM/PM", 5) || !strncmp(p, "am/pm", 5) || !strncmp(p, "A/P", 3))
            half = 1;
    int after_hour = 0;
    for (const char *p = code; *p && *p != ';';) {
        int c = low((unsigned char)*p), n = 1;
        while (low((unsigned char)p[n]) == c)
            n++;
        if (c == '"') {
            const char *end = strchr(p + 1, '"');
            if (!end)
                break;
            add_n(t, p + 1, (int)(end - p - 1));
            p = end + 1;
            continue;
        }
        if (c == '\\') {
            if (!p[1])
                break;
            add_n(t, p + 1, utf8_len(p + 1));
            p += 1 + utf8_len(p + 1);
            continue;
        }
        if (c == '_' || c == '*') {
            p += p[1] ? 2 : 1;
            continue;
        }
        if (c == '[') {
            const char *end = strchr(p, ']');
            if (!end)
                break;
            if (low((unsigned char)p[1]) == 'h') {
                add_num(t, w->hours, 1);
                after_hour = 1;
            }
            p = end + 1;
            continue;
        }
        if (!strncmp(p, "AM/PM", 5) || !strncmp(p, "am/pm", 5)) {
            add(t, w->hour < 12 ? "AM" : "PM");
            p += 5;
            continue;
        }
        if (!strncmp(p, "A/P", 3)) {
            add(t, w->hour < 12 ? "A" : "P");
            p += 3;
            continue;
        }
        if (c == 'y') {
            add_num(t, n <= 2 ? w->year % 100 : w->year, n <= 2 ? 2 : 4);
        } else if (c == 'm') {
            /* minutes after an hour, or before seconds; else the month */
            const char *q = p + n;
            while (*q && *q != ';' && !strchr("ydhsm", low((unsigned char)*q)))
                q++;
            if (n <= 2 && (after_hour || low((unsigned char)*q) == 's')) {
                add_num(t, w->minute, n);
                after_hour = 0;
            } else if (n <= 2) {
                add_num(t, w->month, n);
            } else if (n == 3) {
                add_n(t, months[w->month - 1], 3);
            } else if (n == 4) {
                add(t, months[w->month - 1]);
            } else {
                add_n(t, months[w->month - 1], 1);
            }
        } else if (c == 'd') {
            if (n <= 2)
                add_num(t, w->day, n);
            else if (n == 3)
                add_n(t, days[w->weekday], 3);
            else
                add(t, days[w->weekday]);
        } else if (c == 'h') {
            add_num(t, half ? (w->hour + 11) % 12 + 1 : w->hour, n > 2 ? 2 : n);
            after_hour = 1;
        } else if (c == 's') {
            add_num(t, w->second, n > 2 ? 2 : n);
        } else {
            n = utf8_len(p);
            add_n(t, p, n);
        }
        p += n;
    }
}

/* --- numbers -------------------------------------------------------------------------- */

/* The figures' place in a section: [*from, *to), or 0 if it has none. */
static int figures(const char *p, const char *end, const char **from, const char **to)
{
    for (; p < end; p++) {
        if (*p == '"') {
            do
                p++;
            while (p < end && *p != '"');
        } else if (*p == '\\' || *p == '_' || *p == '*') {
            p++;
        } else if (*p == '[') {
            while (p < end && *p != ']')
                p++;
        } else if (*p == '0' || *p == '#' || *p == '?') {
            *from = p;
            while (p < end && (strchr("0#?,.", *p) ||
                               ((*p == 'E' || *p == 'e') && p + 1 < end && (p[1] == '+' || p[1] == '-'))))
                p += *p == 'E' || *p == 'e' ? 2 : 1;
            *to = p;
            return 1;
        }
    }
    return 0;
}

/* The words round the figures. */
static void words(const char *p, const char *end, struct to *t)
{
    while (p < end) {
        if (*p == '"') {
            const char *q = p + 1;
            while (q < end && *q != '"')
                q++;
            add_n(t, p + 1, (int)(q - p - 1));
            p = q + 1;
        } else if (*p == '\\') {
            if (p + 1 >= end)
                break;
            add_n(t, p + 1, utf8_len(p + 1));
            p += 1 + utf8_len(p + 1);
        } else if (*p == '_') {                 /* room the width of the next one */
            add(t, " ");
            p += 2;
        } else if (*p == '*') {                 /* "fill with": nothing here */
            p += 2;
        } else if (*p == '[') {
            if (p[1] == '$') {                  /* [$€-40C]: the money sign */
                const char *q = p + 2;
                while (q < end && *q != ']' && *q != '-')
                    q++;
                add_n(t, p + 2, (int)(q - p - 2));
            }
            while (p < end && *p != ']')
                p++;
            p++;
        } else {
            int n = utf8_len(p);
            add_n(t, p, n);
            p += n;
        }
    }
}

static void format_figures(const char *from, const char *to_, double v, struct to *t)
{
    int least = 0, most = 0, whole_least = 0, point = 0, thousands = 0, science = 0, thousandth = 0;
    const char *p;
    for (p = from; p < to_; p++) {
        if (*p == 'E' || *p == 'e') {
            science = 1;
            break;
        }
        if (*p == '.') {
            point = 1;
        } else if (*p == ',') {
            const char *q = p + 1;
            while (q < to_ && *q == ',')
                q++;
            if (q >= to_ || *q == '.')
                thousandth++;                   /* a comma at the end: in thousands */
            else
                thousands = 1;
        } else if (point) {
            most++;
            if (*p == '0')
                least = most;
        } else if (*p == '0') {
            whole_least++;
        }
    }
    if (most > 15)
        most = 15, least = least > 15 ? 15 : least;
    if (whole_least > 20)
        whole_least = 20;
    while (thousandth--)
        v /= 1000;
    char s[400];
    if (science) {
        snprintf(s, sizeof(s), "%.*E", most, v);
        add(t, s);
        return;
    }
    if (fabs(v) >= 1e21) {
        xlfmt_plain(v, 10, s, sizeof(s));
        add(t, s);
        return;
    }
    /* a hair up, so 2.675 rounds as it reads */
    snprintf(s, sizeof(s), "%.*f", most, v + v * 4e-16);
    char *dot = strchr(s, '.');
    int whole = dot ? (int)(dot - s) : (int)strlen(s);
    char *decimals = dot ? dot + 1 : s + whole;
    int nd = (int)strlen(decimals);
    while (nd > least && decimals[nd - 1] == '0')
        nd--;
    if (whole == 1 && s[0] == '0' && !whole_least)
        whole = 0;
    for (int i = whole; i < whole_least; i++) {
        add(t, "0");
        if (thousands && (whole_least - 1 - i) % 3 == 0 && whole_least - 1 - i)
            add(t, ",");
    }
    for (int i = 0; i < whole; i++) {
        add_n(t, s + i, 1);
        if (thousands && (whole - 1 - i) % 3 == 0 && whole - 1 - i)
            add(t, ",");
    }
    if (nd) {
        add(t, ".");
        add_n(t, decimals, nd);
    }
}

void xlfmt_number(const char *code, double v, int date1904, char *out, int room)
{
    if (room <= 0)
        return;
    out[0] = 0;
    if (!code || !strcmp(code, "General") || !strcmp(code, "@")) {
        xlfmt_plain(v, 11, out, room);
        return;
    }
    struct to t = { out, 0, room };
    enum xlfmt_kind kind = xlfmt_kind(code);
    if (kind == XLFMT_DATE || kind == XLFMT_TIME) {
        struct when w;
        if (when_of(v, date1904, &w))
            add(&t, "########");
        else
            format_when(code, &w, &t);
        return;
    }
    /* sections: positive; negative; zero */
    const char *sec[4], *end[4];
    int n = 0;
    const char *p = code;
    sec[0] = p;
    for (; *p && n < 3; p++) {
        if (*p == '"') {
            while (p[1] && p[1] != '"')
                p++;
            if (p[1])
                p++;
        } else if (*p == '\\' && p[1]) {
            p++;
        } else if (*p == ';') {
            end[n++] = p;
            sec[n] = p + 1;
        }
    }
    end[n] = code + strlen(code);
    n++;
    int which = 0, sign = v < 0;
    if (v < 0 && n > 1)
        which = 1, sign = 0;
    else if (v == 0 && n > 2)
        which = 2;
    v = fabs(v);
    if (end[which] - sec[which] == 7 && !strncmp(sec[which], "General", 7)) {
        char s[40];
        xlfmt_plain(sign ? -v : v, 11, s, sizeof(s));
        add(&t, s);
        return;
    }
    const char *from = 0, *to_ = 0;
    if (!figures(sec[which], end[which], &from, &to_)) {
        words(sec[which], end[which], &t);      /* "-" for nothing, say */
        return;
    }
    if (kind == XLFMT_PERCENT)
        v *= 100;
    if (sign && v != 0)
        add(&t, "-");
    words(sec[which], from, &t);
    format_figures(from, to_, v, &t);
    words(to_, end[which], &t);
}

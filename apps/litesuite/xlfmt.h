/* How a spreadsheet shows a number: Excel's format codes, near enough. Whole
 * numbers and decimals, thousands, percentages, money signs, E notation, dates
 * and times. Colours, widths and fractions are left out. */
#ifndef LITESUITE_XLFMT_H
#define LITESUITE_XLFMT_H

enum xlfmt_kind { XLFMT_NUMBER, XLFMT_PERCENT, XLFMT_DATE, XLFMT_TIME, XLFMT_TEXT };

/* The code of one of Excel's own formats (14: a date), or NULL. */
const char *xlfmt_builtin(int id);
enum xlfmt_kind xlfmt_kind(const char *code);
/* v as `code` says (NULL or "General": as plain as can be). UTF-8, cut to fit. */
void xlfmt_number(const char *code, double v, int date1904, char *out, int room);
/* A number as short as it can be without losing any of `digits` figures. */
void xlfmt_plain(double v, int digits, char *out, int room);

/* A day as the number a spreadsheet keeps for it, or -1: no such day. */
double xlfmt_date(int year, int month, int day, int date1904);

#endif

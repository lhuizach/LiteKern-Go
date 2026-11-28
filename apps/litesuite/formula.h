/* Spreadsheet formulas: + - * / ^ & %, comparisons, brackets, cells and ranges
 * (other sheets' too), and the functions in formula.c's list. Anything else is
 * "can't": the file's own answer stays. */
#ifndef LITESUITE_FORMULA_H
#define LITESUITE_FORMULA_H

#include "xlsx.h"

enum fm_check { FM_OK, FM_BAD, FM_UNKNOWN };

/* Could this (without the '=') be worked out? Looks at the writing only. */
enum fm_check fm_check(const struct xl_book *b, const char *text);

/* Works out every formula in the workbook into its cell's `out` through `done`:
 * called once per formula cell with its answer, or NULL if it can't be worked
 * out (an unknown function, or it needs its own answer: *circular then). done
 * takes the answer's string over. 0, or -1 without memory. */
int fm_all(struct xl_book *b, void (*done)(struct xl_cell *c, struct xl_value *answer, int circular),
           void (*busy)(void));

/* The formula as it would be `rows` down and `cols` right: references without a
 * $ move (how shared formulas are written). malloc'd, or NULL. */
char *fm_shift(const char *text, int rows, int cols);

#endif

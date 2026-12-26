/* Which way each letter of a line runs (Unicode's rules, by FriBidi), and the order its runs are drawn in. No GL, no
   fonts: tests build this alone. */
#ifndef SB_BIDI_H
#define SB_BIDI_H
#include <stdint.h>
/* one level per character; rtl: the app is in a right-to-left language. Returns the line's own direction (1: right to
   left): a line with no right-to-left letter at all is laid out left to right */
int bidi_levels(const uint32_t *cps, int n, int rtl, signed char *levels);
/* the runs' places from left to right: map[k] is the run drawn k-th; levels: one per run */
void bidi_order(const signed char *levels, int n, int *map);
#endif

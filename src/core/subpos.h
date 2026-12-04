#pragma once
#include <stdio.h>
#include <string.h>
/* Where the subtitles sit: "subsPos" holds how far they move from the place they have always had, in percent of the
   picture's height (negative: down, positive: up; 0, the default, changes nothing). A value that is not exactly one of
   this list reads as 0. Down is kept small: the lines already stand 8 % above the foot of the screen (#17). */
static const int SUBPOS_PCT[] = { -4, -2, 0, 3, 6, 10, 15, 20, 30 };
#define SUBPOS_N ((int)(sizeof SUBPOS_PCT / sizeof *SUBPOS_PCT))
#define SUBPOS_DEF 2
static inline int subpos_id(const char *v) {
  if (!v)
    return SUBPOS_DEF;
  for (int i = 0; i < SUBPOS_N; i++) {
    char s[8];
    snprintf(s, sizeof s, "%d", SUBPOS_PCT[i]);
    if (!strcmp(v, s))
      return i;
  }
  return SUBPOS_DEF;
}
static inline int subpos_next(int id) { /* the next higher, after the highest the lowest */
  return (id + 1) % SUBPOS_N;
}

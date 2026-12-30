#pragma once
/* A subtitle line wider than the picture is broken into rows, as the TVs' own players and libass do: a one-line cue at
   the larger sizes ran off both sides of the screen. The rows are about as long as each other (no last word alone). */
#include "ui/text.h"
#include <string.h>
#define SUBWRAP_ROWS 8
#define SUBWRAP_KEPT 12 /* lines kept broken: more than are on the screen at once, as each frame draws them again */
/* a line's own direction, whatever the app's language: right to left when most of its letters are (Hebrew, Arabic,
   Persian), else its full stops and the two halves of a line with a Latin name in it change places. was: for a line
   without letters */
static inline int sub_rtl(const char *s, int was) {
  int rtl = 0, ltr = 0;
  for (const unsigned char *c = (const unsigned char *)s; *c; c++) {
    rtl += *c >= 0xd6 && *c <= 0xdf && c[1]; /* U+0590 to U+07FF: Hebrew, Arabic, Syriac, Thaana */
    ltr += (*c | 32) >= 'a' && (*c | 32) <= 'z';
    ltr += (*c >= 0xc3 && *c < 0xd6) || (*c >= 0xe0 && *c < 0xef && *c != 0xe2); /* (0xE2: marks, notes; 0xEF: forms) */
  }
  return rtl || ltr ? rtl >= ltr : was;
}
/* the rows a greedy break at `w` makes; `at` gets where each begins and n+1 the end */
static inline int subwrap_at(const char *s, float w, int px, int weight, size_t at[SUBWRAP_ROWS + 1]) {
  size_t len = strlen(s), o = 0;
  int n = 0;
  while (o < len && n < SUBWRAP_ROWS) {
    size_t next = 0;
    at[n++] = o;
    if (n == SUBWRAP_ROWS || !text_wrap_page(s + o, w, 1, px, weight, 0, &next) || !next)
      break; /* (the last row takes the rest) */
    o += next;
  }
  at[n] = len;
  return n;
}
/* the rows of one line; what it returns in `rows` stays good for the next SUBWRAP_KEPT - 1 lines asked */
static inline int sub_wrap(const char *s, float maxW, int px, int weight, const char *rows[SUBWRAP_ROWS]) {
  static struct {
    char src[1024], out[1024 + SUBWRAP_ROWS];
    float maxW;
    int px, weight, n;
    unsigned short row[SUBWRAP_ROWS];
  } kept[SUBWRAP_KEPT], *k;
  static int turn;
  size_t len = strlen(s);
  float w = len < sizeof k->src ? text_width(s, px, weight, 0) : 0;
  if (w <= maxW) {
    rows[0] = s;
    return 1;
  }
  k = NULL;
  for (int i = 0; i < SUBWRAP_KEPT && !k; i++)
    if (kept[i].n && kept[i].px == px && kept[i].weight == weight && kept[i].maxW == maxW && !strcmp(kept[i].src, s))
      k = &kept[i];
  if (!k) {
    size_t at[SUBWRAP_ROWS + 1], best[SUBWRAP_ROWS + 1];
    int n = subwrap_at(s, maxW, px, weight, best);
    float lo = w / n, hi = maxW;
    for (int i = 0; i < 4 && n < SUBWRAP_ROWS; i++) { /* narrower while it takes no more rows */
      float mid = (lo + hi) / 2;
      if (subwrap_at(s, mid, px, weight, at) == n) {
        memcpy(best, at, sizeof best);
        hi = mid;
      } else
        lo = mid;
    }
    k = &kept[turn++ % SUBWRAP_KEPT];
    memcpy(k->src, s, len + 1);
    k->maxW = maxW;
    k->px = px;
    k->weight = weight;
    k->n = n;
    char *o = k->out;
    for (int i = 0; i < n; i++) {
      size_t a = best[i], b = best[i + 1];
      while (a < b && s[a] == ' ')
        a++;
      while (b > a && s[b - 1] == ' ')
        b--;
      k->row[i] = (unsigned short)(o - k->out);
      memcpy(o, s + a, b - a);
      o += b - a;
      *o++ = 0;
    }
  }
  for (int i = 0; i < k->n; i++)
    rows[i] = k->out + k->row[i];
  return k->n;
}

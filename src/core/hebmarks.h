#ifndef SB_HEBMARKS_H
#define SB_HEBMARKS_H
#include <stdlib.h>
#include <string.h>
/* Hebrew subtitles typed for a player that lays every line out from the left: each line's last mark stands before its
   first letter (".שלום") and a speaker's dash after the last one. Read as it is meant now, the mark would stand at the
   wrong end of every line. It is a habit of the whole file, or of the whole track in a video, so it is told by all of
   its lines: most marks before their line, next to none after one. */
typedef struct {
  int first, last; /* lines with a mark before the first letter, and after the last one */
} HebMarks;
static inline int hebmarks_is(char c) {
  return c && strchr(".,?!:;", c) != NULL;
}
static inline int hebmarks_row(const char *a, const char *z) { /* its first letter is one (two bytes, D6 90 to D7 BF) */
  for (; a < z; a++) {
    unsigned char c = (unsigned char)*a;
    if ((c | 32) >= 'a' && (c | 32) <= 'z')
      return 0;
    if (c >= 0x80)
      return (c == 0xd6 && z - a > 1 && (unsigned char)a[1] >= 0x90) || c == 0xd7;
  }
  return 0;
}
static inline void hebmarks_count(HebMarks *m, const char *t) {
  for (const char *a = t, *z; a; a = *z ? z + 1 : NULL) {
    z = a + strcspn(a, "\n");
    if (hebmarks_row(a, z)) {
      m->first += hebmarks_is(*a);
      m->last += hebmarks_is(z[-1]);
    }
  }
}
static inline int hebmarks_old(const HebMarks *m) {
  return m->first >= 3 && m->first >= m->last * 4;
}
static inline void hebmarks_turn_row(char *a,
                                     char *z) { /* the marks before it go after it, the dash after it before it */
  char *m = a, *d = z, *out;
  while (m < z && hebmarks_is(*m))
    m++;
  while (d > m && (d[-1] == '-' || d[-1] == ' '))
    d--;
  if ((m == a && d == z) || !(out = malloc((size_t)(z - a))))
    return;
  size_t o = 0;
  for (char *p = z; p > d;)
    out[o++] = *--p;
  memcpy(out + o, m, (size_t)(d - m));
  o += (size_t)(d - m);
  for (char *p = m; p > a;)
    out[o++] = *--p;
  memcpy(a, out, o);
  free(out);
}
static inline void hebmarks_turn(char *t) { /* its rows, each as long as it was */
  for (char *a = t, *z; a; a = *z ? z + 1 : NULL) {
    z = a + strcspn(a, "\n");
    if (hebmarks_row(a, z))
      hebmarks_turn_row(a, z);
  }
}
#endif

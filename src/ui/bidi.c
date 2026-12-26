#include "ui/bidi.h"
#include <fribidi.h>
#include <stdlib.h>
#include <string.h>

/* " · ": the dot between two facts of a line ("4.2 GB · 12 seeds · Torrentio") */
static int fact_dot(const uint32_t *c, int n, int i) {
  return c[i] == 0xb7 && i > 0 && i + 1 < n && c[i - 1] == ' ' && c[i + 1] == ' ';
}
int bidi_levels(const uint32_t *cps, int n, int rtl, signed char *levels) {
  memset(levels, 0, (size_t)n);
  int dots = 0;
  for (int i = 0; i < n; i++)
    dots += fact_dot(cps, n, i);
  /* On a right-to-left line each fact is laid out by itself, as if it stood alone: by the rules for one sentence "4.2
     GB · 12" is one left-to-right piece less its first number, and came out as "GB · 12 4.2". FSI and PDI go round each
     fact (into a copy: the line keeps its letters) */
  int cap = n + 2 * (dots + 1), m = 0;
  FriBidiChar *c = malloc((size_t)cap * sizeof *c);
  FriBidiCharType *types = malloc((size_t)cap * sizeof *types);
  FriBidiBracketType *brk = malloc((size_t)cap * sizeof *brk);
  FriBidiLevel *lv = malloc((size_t)cap * sizeof *lv);
  int *from = malloc((size_t)cap * sizeof *from);
  FriBidiParType base = FRIBIDI_PAR_LTR;
  if (n > 0 && c && types && brk && lv && from) {
    if (rtl) { /* (an addon's stream name, a Latin title: else its emoji and numbers jump to the far end) */
      fribidi_get_bidi_types((const FriBidiChar *)cps, n, types);
      for (int i = 0; i < n && base == FRIBIDI_PAR_LTR; i++)
        if (FRIBIDI_IS_RTL(types[i]))
          base = FRIBIDI_PAR_RTL;
    }
    int cut = dots && base == FRIBIDI_PAR_RTL;
    for (int i = 0, in = 0; i < n; i++) {
      int sep = 0;
      if (cut && cps[i] == ' ') { /* (the spaces beside a dot stay outside) */
        int a = i, b = i;
        while (a > 0 && cps[a] == ' ')
          a--;
        while (b < n - 1 && cps[b] == ' ')
          b++;
        sep = fact_dot(cps, n, a) || fact_dot(cps, n, b);
      } else if (cut)
        sep = fact_dot(cps, n, i);
      if (cut && in == sep) {
        in = !sep;
        c[m] = in ? 0x2068 : 0x2069;
        from[m++] = -1;
      }
      c[m] = cps[i];
      from[m++] = i;
    }
    fribidi_get_bidi_types(c, m, types);
    fribidi_get_bracket_types(c, m, types, brk);
    if (fribidi_get_par_embedding_levels_ex(types, brk, m, &base, lv))
      for (int k = 0; k < m; k++)
        if (from[k] >= 0)
          levels[from[k]] = lv[k];
  }
  free(c);
  free(types);
  free(brk);
  free(lv);
  free(from);
  return base == FRIBIDI_PAR_RTL;
}
void bidi_order(const signed char *levels, int n, int *map) {
  int top = 0;
  for (int i = 0; i < n; i++) {
    map[i] = i;
    if (levels[i] > top)
      top = levels[i];
  }
  for (int l = top; l > 0; l--) /* the rules' L2: from the highest level down, each stretch at it or over it turns */
    for (int i = 0; i < n; i++) {
      int j = i;
      while (j < n && levels[j] >= l)
        j++;
      for (int a = i, b = j - 1; a < b; a++, b--) {
        int t = map[a];
        map[a] = map[b];
        map[b] = t;
      }
      if (j > i)
        i = j;
    }
}

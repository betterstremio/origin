/* core/fontnames.h: the names of the fonts the app brings, of a made-up collection, and of files cut or broken
   anywhere; the fonts styles and lines ask for. Run by tests/fontnames/run.sh with the assets folder. */
#include "core/fontnames.h"
#include <stdio.h>

static int fails;
static void check(const char *what, int ok) {
  printf("  %-66s %s\n", what, ok ? "ok" : "FAIL");
  fails += !ok;
}
/* a file in memory. What is handed out is a copy of exactly n bytes, freed at the next call: reading outside it, or
   keeping it, is seen by the sanitizers */
typedef struct {
  const unsigned char *d;
  long n, most;
  unsigned char *copy;
  int gets, failAt;
} Mem;
static const unsigned char *get(void *ud, long at, long n) {
  Mem *m = ud;
  free(m->copy);
  m->copy = NULL;
  if (++m->gets == m->failAt || at < 0 || n < 0 || at > m->n || n > m->n - at)
    return NULL;
  if (n > m->most)
    m->most = n;
  m->copy = malloc(n ? (size_t)n : 1);
  memcpy(m->copy, m->d + at, (size_t)n);
  return m->copy;
}
static char *names(const unsigned char *d, long n, int failAt, Mem *out) {
  Mem m = { d, n, 0, NULL, 0, failAt };
  char *l = font_names(get, &m, n);
  free(m.copy);
  if (out)
    *out = m;
  return l;
}
static int has(const char *list, const char *name) {
  return font_listed(list, name, strlen(name));
}
static void put(unsigned char *b, unsigned long v, int n) {
  while (n--)
    b[n] = (unsigned char)v, v >>= 8;
}
/* a face at `at` whose name table is at `tab`: a Windows name, one of a byte a letter, one of a kind not looked at */
static void face(unsigned char *b, long at, long tab, const char *wide, const char *narrow) {
  size_t w = strlen(wide), k = strlen(narrow);
  put(b + at, 0x10000, 4);
  put(b + at + 4, 1, 2);
  memcpy(b + at + 12, "name", 4);
  put(b + at + 20, (unsigned long)tab, 4);
  put(b + at + 24, 42 + w * 2 + k, 4);
  put(b + tab + 2, 3, 2);
  put(b + tab + 4, 42, 2);
  unsigned char *r = b + tab + 6;
  put(r, 3, 2), put(r + 6, 1, 2), put(r + 8, w * 2, 2), put(r + 10, 0, 2);
  r += 12;
  put(r, 1, 2), put(r + 6, 6, 2), put(r + 8, k, 2), put(r + 10, w * 2, 2);
  r += 12;
  put(r, 3, 2), put(r + 6, 5, 2), put(r + 8, 4, 2), put(r + 10, 0, 2);
  for (size_t i = 0; i < w; i++)
    put(b + tab + 42 + 2 * i, (unsigned char)wide[i], 2);
  memcpy(b + tab + 42 + 2 * w, narrow, k);
}
static void files(const char *dir) {
  static const struct {
    const char *file, *family;
  } F[] = { { "OnestVariable.ttf", "onest" }, { "NotoSansArabic.ttf", "noto sans arabic" } };
  for (int i = 0; i < 2; i++) {
    char p[1024];
    snprintf(p, sizeof p, "%s/fonts/%s", dir, F[i].file);
    FILE *f = fopen(p, "rb");
    if (!f) {
      check(F[i].file, 0);
      continue;
    }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    unsigned char *d = malloc((size_t)n);
    if (fread(d, 1, (size_t)n, f) != (size_t)n)
      n = 0;
    fclose(f);
    Mem m;
    char *l = names(d, n, 0, &m), what[128];
    snprintf(what, sizeof what, "%s goes by \"%s\"", F[i].file, F[i].family);
    check(what, has(l, F[i].family) && !has(l, "arial"));
    check("... told from a few small parts", m.gets <= 4 && m.most < 32768);
    free(l);
    /* a read that fails, a file cut or changed anywhere: names or none, nothing outside is read */
    for (int k = 1; k <= 4; k++)
      free(names(d, n, k, NULL));
    for (long cut = 0; cut < n; cut += cut < 600 ? 7 : 997)
      free(names(d, cut, 0, NULL));
    unsigned seed = 1;
    for (int k = 0; k < 3000; k++) {
      long at = (long)((seed = seed * 1103515245u + 12345u) >> 8) % 600;
      unsigned char was = d[at];
      d[at] = (unsigned char)(seed >> 3);
      free(names(d, n, 0, NULL));
      d[at] = was;
    }
    free(d);
  }
}
int main(int argc, char **argv) {
  printf("fontnames:\n");
  files(argc > 1 ? argv[1] : "assets");

  static unsigned char ttc[1200];
  memcpy(ttc, "ttcf", 4);
  put(ttc + 8, 2, 4);
  put(ttc + 12, 100, 4);
  put(ttc + 16, 200, 4);
  face(ttc, 100, 400, "Mincho One", "MinchoOne-Bold");
  face(ttc, 200, 700, "Mincho Two", "MinchoTwo-Bold");
  char *l = names(ttc, sizeof ttc, 0, NULL);
  check("a collection goes by the names of all its fonts",
        has(l, "mincho one") && has(l, "mincho two") && has(l, "minchoone-bold") && has(l, "minchotwo-bold"));
  check("... and by no part of a name", !has(l, "mincho") && !has(l, "mincho on") && !has(l, ""));
  free(l);
  check("... which cannot be told when a part cannot be read",
        !names(ttc, sizeof ttc, 5, NULL) && !names(ttc, 750, 0, NULL));
  memcpy(ttc + 112, "nope", 4);
  memcpy(ttc + 212, "nope", 4);
  l = names(ttc, sizeof ttc, 0, NULL);
  check("a font without names has none", l && !*l);
  free(l);
  /* 21,000 records, each another part of the same 40 KB: 20 MB of names if all were kept */
  long many = 21000, bn = 28 + 6 + 12 * many + 40000;
  unsigned char *big = calloc(1, (size_t)bn);
  put(big, 0x10000, 4);
  put(big + 4, 1, 2);
  memcpy(big + 12, "name", 4);
  put(big + 20, 28, 4);
  put(big + 24, (unsigned long)(bn - 28), 4);
  put(big + 30, (unsigned long)many, 2);
  put(big + 32, 60000, 2);
  for (long i = 0; i < many; i++) {
    unsigned char *r = big + 34 + 12 * i;
    put(r, 1, 2), put(r + 6, 1, 2), put(r + 8, 1000, 2), put(r + 10, (unsigned long)i, 2);
  }
  for (long i = 28 + 60000; i < bn; i++)
    big[i] = big[i] ? big[i] : (unsigned char)('a' + i * i % 23);
  l = names(big, bn, 0, NULL);
  check("a font made to have endless names: the list has an end", l && *l && strlen(l) < FONT_LIST_MAX);
  free(l);
  free(big);
  check("another kind of file: not known", !names((const unsigned char *)"\xff\xd8\xff\xe0 a picture...", 20, 0, NULL));

  char *a = NULL;
  check("a name is asked for once, whatever its letters' size",
        font_ask(&a, "Cabin F", 7) && !font_ask(&a, "CABIN f", 7) && !font_ask(&a, " @Cabin F ", 10));
  check("... and an empty one never", !font_ask(&a, "", 0) && !font_ask(&a, " @", 2) && !strcmp(a, "cabin f\n"));
  check("a line that changes no font", !font_ask_line(&a, "{\\an8\\b1\\pos(1,2)}Some words fn"));
  check("a line that changes it twice",
        font_ask_line(&a, "{\\an8\\fnMonkeys Twenty\\fs20}one{\\fn@Foo (TT)}two{\\fn}three") == 2);
  check("... has both names", has(a, "monkeys twenty") && has(a, "foo (tt)"));
  check("one inside \\t(...)", font_ask_line(&a, "{\\t(0,100,\\fnWave)}x") == 1 && has(a, "wave"));
  check("one without its end",
        font_ask_line(&a, "{\\fnLast One") == 1 && has(a, "last one") && !font_ask_line(&a, "{\\fn"));
  for (int i = 0; i < 200000; i++) {
    char t[32];
    snprintf(t, sizeof t, "{\\fnF%d}", i);
    font_ask_line(&a, t);
  }
  check("lines that ask for endless fonts: the list has an end", strlen(a) < FONT_LIST_MAX && has(a, "wave"));
  free(a);
  a = NULL;
  const char *jp = "\xe6\xad\xa3 GBK";
  static unsigned char one[600];
  face(one, 0, 100, "x", "y");
  put(one + 100 + 6 + 8, 10, 2); /* the Windows name: five letters, the first of them Chinese */
  static const unsigned short W[5] = { 0x6b63, ' ', 'G', 'B', 'K' };
  for (int i = 0; i < 5; i++)
    put(one + 142 + 2 * i, W[i], 2);
  put(one + 24, 60, 4);
  l = names(one, sizeof one, 0, NULL);
  check("a name in other letters is the same in the font and the script",
        font_ask(&a, jp, strlen(jp)) && has(a, "\xe6\xad\xa3 gbk") && has(l, "\xe6\xad\xa3 gbk"));
  free(l);
  free(a);
  printf(fails ? "%d FAILED\n" : "all ok\n", fails);
  return fails != 0;
}

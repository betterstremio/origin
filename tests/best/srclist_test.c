/* What a streams list keeps and shows of one addon's answer (src/core/srclist.c) */
#include "core/srclist.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *T(const char *en) {
  return en;
}
const char *T1(const char *en, const char *k, const char *v) {
  (void)k;
  (void)v;
  return en;
}
const TvCaps *best_caps(void) {
  return NULL;
}
double best_net_mbps(void) {
  return 0;
}

static int fails;
#define CHECK(c, ...)                            \
  do {                                           \
    if (!(c)) {                                  \
      printf("FAIL %s:%d ", __FILE__, __LINE__); \
      printf(__VA_ARGS__);                       \
      printf("\n");                              \
      fails++;                                   \
    }                                            \
  } while (0)

/* n streams: as many of each as told, in that order; url: the place in the answer */
typedef struct {
  int n;
  const char *title;
} Part;
static Stream *answer(const Part *p, int parts, int *n) {
  *n = 0;
  for (int i = 0; i < parts; i++)
    *n += p[i].n;
  Stream *s = calloc((size_t)*n, sizeof *s);
  for (int i = 0, k = 0; i < parts; i++)
    for (int j = 0; j < p[i].n; j++, k++) {
      snprintf(s[k].addon, sizeof s[k].addon, "Addon");
      snprintf(s[k].title, sizeof s[k].title, "Film 2020 %s", p[i].title);
      snprintf(s[k].url, sizeof s[k].url, "http://h/%d", k);
    }
  return s;
}
static int count(const SrcList *l, const char *word) {
  int c = 0;
  for (int i = 0; i < l->n; i++)
    c += strstr(srclist_at(l, i)->title, word) != NULL;
  return c;
}
static int place(const Stream *s) {
  return atoi(s->url + 9);
}
static int in_order(const SrcList *l) {
  for (int i = 1; i < l->n; i++)
    if (place(srclist_at(l, i)) <= place(srclist_at(l, i - 1)))
      return 0;
  return 1;
}

int main(void) {
  BestLangs none = { "", "", "" }, eng = { "eng", "", "" };
  SrcList l;
  memset(&l, 0, sizeof l);
  int n;

  /* the audit's addon: 60 in 4K, then 40 in 1080p. There is room for all of them */
  Part many[] = { { 60, "2160p" }, { 40, "1080p" } };
  Stream *s = answer(many, 2, &n);
  srclist_take(&l, s, n, SRCLIST_MAX, 110, &none, 0, 0);
  CHECK(l.n == 100 && srclist_total(&l, 0) == 100 && in_order(&l), "100 streams: %d of %d", l.n, srclist_total(&l, 0));

  /* with room for 40: half of each, the first ones of each, still in the addon's order */
  s = answer(many, 2, &n);
  srclist_take(&l, s, n, 40, 110, &none, 0, 0);
  CHECK(l.n == 40 && srclist_total(&l, 0) == 100, "cut: %d of %d", l.n, srclist_total(&l, 0));
  CHECK(count(&l, "2160p") >= 19 && count(&l, "1080p") >= 19, "%d in 4K, %d in 1080p", count(&l, "2160p"),
        count(&l, "1080p"));
  CHECK(in_order(&l) && place(srclist_at(&l, 0)) == 0, "the addon's order is kept");

  /* a kind with few streams is kept whole, what it leaves goes to the others */
  Part few[] = { { 300, "2160p" }, { 80, "1080p" }, { 5, "720p" }, { 2, "cam" } };
  s = answer(few, 4, &n);
  srclist_take(&l, s, n, SRCLIST_MAX, 110, &none, 0, 0);
  CHECK(l.n == SRCLIST_MAX && count(&l, "720p") == 5 && count(&l, "cam") == 2, "few: %d rows, %d in 720p", l.n,
        count(&l, "720p"));
  CHECK(count(&l, "1080p") >= 70 && count(&l, "2160p") >= 70, "few: %d, %d", count(&l, "2160p"), count(&l, "1080p"));

  /* the user's language goes before the resolution, unless the addon's order is preserved */
  Part lang[] = { { 60, "2160p FRENCH" }, { 30, "1080p ENGLISH" } };
  s = answer(lang, 2, &n);
  srclist_take(&l, s, n, 40, 110, &eng, 0, 0);
  CHECK(l.n == 40 && count(&l, "ENGLISH") == 30 && strstr(srclist_at(&l, 0)->title, "ENGLISH"), "language first: %d",
        count(&l, "ENGLISH"));
  s = answer(lang, 2, &n);
  srclist_take(&l, s, n, 40, 110, &eng, 0, 1);
  CHECK(in_order(&l) && count(&l, "ENGLISH") >= 19, "preserved order: %d", count(&l, "ENGLISH"));

  /* the rows again in another language: the streams stay where they are (the list's focus is a place in memory) */
  Part two[] = { { 1, "1080p FRENCH" }, { 1, "720p ENGLISH" } };
  s = answer(two, 2, &n);
  srclist_take(&l, s, n, SRCLIST_MAX, 110, &none, 0, 0);
  const Stream *fr = srclist_at(&l, 0);
  srclist_rows(&l, &eng, 0, 0);
  CHECK(l.n == 2 && srclist_at(&l, 1) == fr, "rows again");

  /* fewer rows than streams (the All tab): some of each, and the focused one whatever its place */
  s = answer(many, 2, &n);
  srclist_take(&l, s, n, SRCLIST_MAX, 110, &none, 0, 0);
  unsigned char keep[SRCLIST_MAX];
  srclist_share(&l, 10, 99, keep);
  int k4 = 0, hd = 0;
  for (int i = 0; i < l.n; i++)
    keep[i] ? i < 60 ? k4++ : hd++ : 0;
  CHECK(k4 + hd == 10 && k4 >= 4 && hd >= 5 && keep[99] && keep[0], "share: %d in 4K, %d in 1080p", k4, hd);

  /* the filter: all, one addon by its place, one resolution of every addon */
  Part mix[] = { { 3, "2160p" }, { 4, "1440p" }, { 5, "1080p" }, { 1, "cam" } };
  s = answer(mix, 4, &n);
  srclist_take(&l, s, n, SRCLIST_MAX, 110, &none, 0, 0);
  CHECK(srclist_passing(&l, 2, -1) == 13 && srclist_passing(&l, 2, 2) == 13 && !srclist_passing(&l, 2, 1),
        "all, this addon, another one");
  CHECK(srclist_passing(&l, 2, SRC_BY_RES + SRC_RES_4K) == 3 && srclist_passing(&l, 7, SRC_BY_RES + SRC_RES_1080) == 9,
        "4K: %d, 1080p with 1440p: %d", srclist_passing(&l, 2, SRC_BY_RES + SRC_RES_4K),
        srclist_passing(&l, 7, SRC_BY_RES + SRC_RES_1080));
  CHECK(!src_filter_res(-1) && !src_filter_res(5) && src_filter_res(SRC_BY_RES + SRC_RES_720) == SRC_RES_720,
        "kinds of filter");

  /* which resolutions are offered: the sharpest first, none when there is nothing to tell apart, the one in use stays
   */
  int out[SRC_RES_N], f1[SRC_RES_N] = { 1, 0, 2, 9, 3 }, f2[SRC_RES_N] = { 0, 0, 0, 9, 0 }, f3[SRC_RES_N] = { 0 };
  CHECK(src_res_filters(f1, -1, out) == 3 && out[0] == SRC_BY_RES + SRC_RES_4K && out[1] == SRC_BY_RES + SRC_RES_1080 &&
            out[2] == SRC_BY_RES + SRC_RES_720,
        "three offered");
  CHECK(!src_res_filters(f2, -1, out) && !src_res_filters(f3, 1, out), "one kind, or nothing: none offered");
  CHECK(src_res_filters(f3, SRC_BY_RES + SRC_RES_720, out) == 1 && out[0] == SRC_BY_RES + SRC_RES_720, "in use: stays");

  srclist_free(&l);
  CHECK(!l.src && !l.n, "freed");
  printf(fails ? "%d failed\n" : "all passed\n", fails);
  return fails != 0;
}

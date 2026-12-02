/* best_first(): "First in the addon's list" takes the first playable stream of the lowest addon, in the order the addon
   returned it, whatever its score (a cam, a huge file, an uncached link are all taken). Exits 1 on the first failure. */
#include "core/best.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* what best.c needs from the rest of the app (as best_test.c) */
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
static void mk(Stream *s, const char *name, const char *url) {
  memset(s, 0, sizeof *s);
  snprintf(s->name, sizeof s->name, "%s", name);
  snprintf(s->url, sizeof s->url, "%s", url);
}
static void expect(const char *what, const Stream *got, const Stream *want, int gotGrp, int wantGrp) {
  if (got != want || (want && gotGrp != wantGrp)) {
    printf("FAIL %s (addon %d, wanted %d)\n", what, gotGrp, wantGrp);
    fails++;
  } else
    printf("ok   %s\n", what);
}

int main(void) {
  Stream s[6];
  const Stream *l[6];
  int g[6], at = -9;

  /* the lowest addon wins, the addon's own order inside it, however the streams arrived */
  mk(&s[0], "b first", "http://b/1");
  mk(&s[1], "a second", "http://a/2");
  mk(&s[2], "a first", "http://a/1");
  g[0] = 1, g[1] = 0, g[2] = 0;
  for (int i = 0; i < 3; i++)
    l[i] = &s[i];
  expect("lowest addon, then the addon's own order", best_first(l, g, 3, &at), &s[1], at, 0);

  /* not ranked: a cam of an earlier addon beats a clean 4K of a later one */
  mk(&s[0], "Movie 2160p REMUX HDR10", "http://b/4k");
  mk(&s[1], "Movie CAMRip 480p", "http://a/cam");
  g[0] = 1, g[1] = 0;
  l[0] = &s[0], l[1] = &s[1];
  expect("a cam of an earlier addon is taken", best_first(l, g, 2, &at), &s[1], at, 0);

  /* a stream without an address (an external link) is passed over: next of its addon, else the next addon */
  mk(&s[0], "opens elsewhere", "");
  mk(&s[1], "plays", "http://a/2");
  mk(&s[2], "later addon", "http://b/1");
  g[0] = 0, g[1] = 0, g[2] = 1;
  for (int i = 0; i < 3; i++)
    l[i] = &s[i];
  expect("no address: the next of the same addon", best_first(l, g, 3, &at), &s[1], at, 0);
  l[0] = &s[0], l[1] = &s[2];
  g[0] = 0, g[1] = 1;
  expect("no address: the next addon", best_first(l, g, 2, &at), &s[2], at, 1);

  /* nothing playable, nothing at all */
  l[0] = &s[0];
  g[0] = 0;
  expect("only an unplayable stream", best_first(l, g, 1, &at), NULL, 0, 0);
  expect("an empty list", best_first(l, g, 0, NULL), NULL, 0, 0);

  /* the same addon twice in a row: the earlier one stays */
  mk(&s[0], "x", "http://a/x");
  mk(&s[1], "y", "http://a/y");
  g[0] = 3, g[1] = 3;
  l[0] = &s[0], l[1] = &s[1];
  expect("the same addon: the first", best_first(l, g, 2, &at), &s[0], at, 3);

  printf(fails ? "%d FAILED\n" : "all passed\n", fails);
  return fails ? 1 : 0;
}

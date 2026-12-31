/* what the list adds to the names of a file's tracks that would read the same (src/core/tracknames.h) */
#include "core/tracknames.h"
#include <stdio.h>
static int bad;
static void eq(const char *what, const VidTrack *t, int n, const int *want) {
  for (int i = 0; i < n; i++)
    if (tn_add(t, n, i) != want[i]) {
      printf("FAIL %s, track %d: %d, not %d\n", what, i + 1, tn_add(t, n, i), want[i]);
      bad++;
    }
}
int main(void) {
  VidTrack group[] = { { .lang = "spa", .name = "BTM" },
                       { .lang = "eng", .name = "btm" },
                       { .lang = "por", .name = "BTM" } };
  eq("one name on all", group, 3, (int[]){ TN_LANG, TN_LANG, TN_LANG });
  VidTrack own[] = { { .lang = "spa", .name = "Castellano" },
                     { .lang = "spa", .name = "Latino" },
                     { .lang = "eng", .name = "SDH" } };
  eq("names of their own", own, 3, (int[]){ 0, 0, 0 });
  VidTrack two[] = { { .lang = "spa", .name = "BTM" },
                     { .lang = "spa", .name = "BTM" },
                     { .lang = "eng", .name = "BTM" } };
  eq("two in one language", two, 3, (int[]){ TN_LANG | TN_NUMBER, TN_LANG | TN_NUMBER, TN_LANG });
  VidTrack bare[] = {
    { .lang = "spa" }, { .lang = "spa", .name = "#" }, { .lang = "eng" }, { .lang = "" }, { .lang = "und" }
  };
  eq("no names", bare, 5, (int[]){ TN_NUMBER, TN_NUMBER, 0, 0, 0 });
  VidTrack none[] = { { .lang = "und", .name = "BTM" }, { .name = "BTM" }, { .lang = "eng", .name = "BTM" } };
  eq("a name and no language", none, 3, (int[]){ TN_NUMBER, TN_NUMBER, TN_LANG });
  printf(bad ? "tracknames: %d FAILED\n" : "tracknames: ok\n", bad);
  return bad != 0;
}

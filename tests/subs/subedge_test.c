#include "core/subedge.h"
#include <assert.h>
#include <math.h>
int main(void) {
  /* the three old background values read as they drew */
  assert(subbg_id(NULL) == 0 && subbg_id("") == 0 && subbg_id("0") == 0);
  assert(subbg_id("1") == 10 && subbg_id(".6") == 6);
  assert(fabsf(subbg_alpha(subbg_id(".6")) - 0.6f) < 1e-6f && subbg_alpha(subbg_id("1")) == 1.0f);
  /* every step comes back from its own text */
  for (int i = 0; i < SUBBG_N; i++) {
    char s[8];
    subbg_value(i, s, sizeof s);
    assert(subbg_id(s) == i);
  }
  assert(subbg_id("0.6") == 6 && subbg_id("0.25") == 3);
  assert(subbg_id("junk") == 0 && subbg_id("6junk") == 0 && subbg_id("-1") == 0 && subbg_id("7") == 10);
  /* the edge: unset or unknown keeps the outline */
  assert(subedge_flags(NULL) == SUBEDGE_OUTLINE && subedge_flags("") == SUBEDGE_OUTLINE);
  assert(subedge_flags("outline") == SUBEDGE_OUTLINE && subedge_flags("junk") == SUBEDGE_OUTLINE);
  assert(subedge_flags("shadow") == SUBEDGE_SHADOW && subedge_flags("none") == 0);
  assert(subedge_flags("both") == (SUBEDGE_OUTLINE | SUBEDGE_SHADOW));
  float off[3][2], al[3];
  subedge_shadow(8, off, al);
  assert(off[0][0] >= 1.0f && off[0][1] >= 1.0f);
  subedge_shadow(76, off, al);
  assert(off[2][0] > off[0][0] && al[2] < al[0]);
  puts("subedge ok");
  return 0;
}

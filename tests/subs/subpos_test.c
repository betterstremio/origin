#include "core/subpos.h"
#include <assert.h>

int main(void) {
  assert(subpos_id(NULL) == SUBPOS_DEF);
  assert(subpos_id("") == SUBPOS_DEF);
  assert(subpos_id("0") == SUBPOS_DEF);
  for (int i = 0; i < SUBPOS_N; i++) {
    char s[8];
    snprintf(s, sizeof s, "%d", SUBPOS_PCT[i]);
    assert(subpos_id(s) == i);
  }
  assert(subpos_id("3junk") == SUBPOS_DEF);
  assert(subpos_id("+3") == SUBPOS_DEF);
  assert(subpos_id(" 3") == SUBPOS_DEF);
  assert(subpos_id("03") == SUBPOS_DEF);
  assert(subpos_id("3.0") == SUBPOS_DEF);
  assert(subpos_id("7") == SUBPOS_DEF);
  assert(subpos_id("99999999999999999999") == SUBPOS_DEF);
  assert(subpos_id("-99999999999999999999") == SUBPOS_DEF);
  assert(subpos_next(SUBPOS_N - 1) == 0 && subpos_next(0) == 1);

  puts("subpos ok");
  return 0;
}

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

  assert(subpos_margin(30, 1080, 0) == 30);
  assert(subpos_margin(30, 1080, 10) == 138);
  assert(subpos_margin(30, 1080, -2) == 30 - 21);
  assert(subpos_margin(10, 1080, -4) == 1);
  assert(subpos_margin(0, 1080, -4) == 0);
  assert(subpos_margin(0, 1080, 6) == 64);
  assert(subpos_margin(30, 1080, 30) == 354);
  assert(subpos_margin(500, 1080, 30) == 540);
  assert(subpos_margin(30, 0, 10) == 30);
  puts("subpos ok");
  return 0;
}

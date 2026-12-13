/* when a heavy file's reading gets another connection */
#include "core/rdpar.h"
#include <stdio.h>

static int bad;
#define CHECK(c)                                  \
  do {                                            \
    if (!(c)) {                                   \
      printf("FAIL line %d: %s\n", __LINE__, #c); \
      bad++;                                      \
    }                                             \
  } while (0)

#define MIB (1024.0 * 1024.0)

int main(void) {
  /* a file of 50 Mb/s; rounds of 8 MiB. 8 MiB in 1 s is 67 Mb/s: under 1.5x, so with little in hand it adds one */
  CHECK(rp_next(2, 8 * MIB, 1.0, 50, 2 * MIB, 8 * MIB) == 3);
  /* the same speed with more than a round in hand: no hurry */
  CHECK(rp_next(2, 8 * MIB, 1.0, 50, 20 * MIB, 8 * MIB) == 2);
  /* fast enough (8 MiB in 0.5 s is 134 Mb/s, over 1.5x of 50): left as it is, however little is in hand */
  CHECK(rp_next(2, 8 * MIB, 0.5, 50, 0, 8 * MIB) == 2);
  /* exactly at the margin counts as fast enough */
  CHECK(rp_next(2, 75e6 / 8, 1.0, 50, 0, 8 * MIB) == 2);
  /* never past RP_MAX, and it only grows */
  int par = 2;
  for (int i = 0; i < 10; i++) {
    int n = rp_next(par, 4 * MIB, 1.0, 50, 0, 8 * MIB);
    CHECK(n >= par && n <= RP_MAX);
    par = n;
  }
  CHECK(par == RP_MAX);
  CHECK(rp_next(RP_MAX, 1, 10, 50, 0, 8 * MIB) == RP_MAX);
  /* a slow round that began with an empty ring: 8 MiB in 4 s is 16 Mb/s on a 50 Mb/s file, and the demuxer had nothing in
     hand when it began, so another connection opens (the old estimate added the file's rate over the round and saw
     more than a round in hand) */
  CHECK(rp_next(2, 8 * MIB, 4.0, 50, 0, 8 * MIB) == 3);
  CHECK(rp_next(2, 8 * MIB, 4.0, 50, 9 * MIB, 8 * MIB) == 2); /* more than a round in hand: no hurry */
  /* nothing known (no rate, no time, nothing read, an impossible count): unchanged */
  CHECK(rp_next(2, 8 * MIB, 1.0, 0, 0, 8 * MIB) == 2);
  CHECK(rp_next(2, 8 * MIB, 0, 50, 0, 8 * MIB) == 2);
  CHECK(rp_next(2, 0, 1.0, 50, 0, 8 * MIB) == 2);
  CHECK(rp_next(0, 8 * MIB, 1.0, 50, 0, 8 * MIB) == 0);
  /* a slow link that more connections cannot mend still stops at RP_MAX (no runaway) */
  par = 2;
  for (int i = 0; i < 100; i++)
    par = rp_next(par, 1 * MIB, 5.0, 80, 0, 8 * MIB);
  CHECK(par == RP_MAX);
  if (bad) {
    printf("%d failed\n", bad);
    return 1;
  }
  printf("rdpar: ok\n");
  return 0;
}

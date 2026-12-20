/* the wheel over a desktop's film as its volume (core/volwheel.h): a notch is 5, a trackpad's swipe moves by its
   travel and not by its number of events, a sideways swipe and a pause behave */
#include "core/volwheel.h"
#include <stdio.h>
#include <string.h>

static int bad;
#define CHECK(c)                                  \
  do {                                            \
    if (!(c)) {                                   \
      printf("FAIL line %d: %s\n", __LINE__, #c); \
      bad++;                                      \
    }                                             \
  } while (0)

/* n events of (dx, dy), 10 ms apart from t: the percent they add up to */
static int run(VolWheel *w, int n, float dx, float dy, int fine, double t) {
  int sum = 0;
  for (int i = 0; i < n; i++)
    sum += vw_turn(w, dx, dy, fine, t + i * 0.01);
  return sum;
}

int main(void) {
  VolWheel w;
  memset(&w, 0, sizeof w);
  /* a mouse: 5 a notch, each way, as before */
  CHECK(vw_turn(&w, 0, 1, 0, 10) == 5);
  CHECK(vw_turn(&w, 0, 1, 0, 10.1) == 5);
  CHECK(vw_turn(&w, 0, -1, 0, 10.2) == -5);
  CHECK(vw_turn(&w, 0, 3, 0, 10.3) == 15); /* a fast spin sends notches together */
  /* a high-resolution wheel on Windows: quarters of a notch add up to the notch */
  memset(&w, 0, sizeof w);
  CHECK(run(&w, 4, 0, .25f, 0, 20) == 5);
  /* a trackpad: 40 events of a tenth each is 4 of travel, 4 percent, not 40 */
  memset(&w, 0, sizeof w);
  CHECK(run(&w, 40, 0, .1f, 1, 30) == 4);
  CHECK(run(&w, 40, 0, -.1f, 1, 31) == -4);
  /* the first tiny events hand out nothing yet */
  memset(&w, 0, sizeof w);
  CHECK(vw_turn(&w, 0, .3f, 1, 40) == 0);
  CHECK(vw_turn(&w, 0, .3f, 1, 40.01) == 0);
  CHECK(vw_turn(&w, 0, .5f, 1, 40.02) == 1);
  /* a turn the other way starts afresh: what was left of the first way is not taken back */
  memset(&w, 0, sizeof w);
  CHECK(vw_turn(&w, 0, .9f, 1, 50) == 0);
  CHECK(vw_turn(&w, 0, -.5f, 1, 50.01) == 0);
  CHECK(vw_turn(&w, 0, -.5f, 1, 50.02) == -1);
  /* a pause drops what was left */
  memset(&w, 0, sizeof w);
  CHECK(vw_turn(&w, 0, .9f, 1, 60) == 0);
  CHECK(vw_turn(&w, 0, .2f, 1, 61) == 0);
  /* a mostly sideways swipe is not the volume's */
  memset(&w, 0, sizeof w);
  CHECK(run(&w, 30, 2, .5f, 1, 70) == 0);
  CHECK(run(&w, 10, -1, .5f, 0, 71) == 0);
  /* nothing up and down at all */
  CHECK(vw_turn(&w, 0, 0, 0, 72) == 0);
  if (bad)
    return 1;
  printf("volwheel: all passed\n");
  return 0;
}

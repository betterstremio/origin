/* the stall watch: when a converted stream is given up, and when it is not */
#include "core/stallwatch.h"
#include <stdio.h>

static int bad;
#define CHECK(c)                                  \
  do {                                            \
    if (!(c)) {                                   \
      printf("FAIL line %d: %s\n", __LINE__, #c); \
      bad++;                                      \
    }                                             \
  } while (0)

/* runs the watch at 10 frames a second: `play` seconds playing then `buf` buffering, repeated for `total` seconds;
   returns the second it gave up at, or -1 */
static double run(StallWatch *w, double t0, double play, double buf, double total, int excuseBuf) {
  double gaveUp = -1;
  for (double t = 0; t < total; t += 0.1) {
    double ph = t - (play + buf) * (int)(t / (play + buf));
    int b = ph >= play;
    if (sw_tick(w, t0 + t, b, b && excuseBuf) && gaveUp < 0)
      gaveUp = t;
  }
  return gaveUp;
}

int main(void) {
  StallWatch w;
  double g;

  /* stalls all the time (3 s in every 6): given up as soon as 30 s are watched with 10 s of buffering */
  sw_reset(&w);
  g = run(&w, 100, 3, 3, 200, 0);
  CHECK(g >= 29.9 && g <= 40);
  CHECK(w.done && w.nStalls >= 5);

  /* given up once only */
  CHECK(sw_tick(&w, 400, 1, 0) == 0);

  /* an occasional stall (2 s in every 30): not given up, and the watch ends after its window */
  sw_reset(&w);
  g = run(&w, 100, 28, 2, 400, 0);
  CHECK(g < 0);
  CHECK(w.done);

  /* the same buffering excused (a seek, a pause, the first wait): nothing counts, nothing is given up */
  sw_reset(&w);
  g = run(&w, 100, 3, 3, 400, 1);
  CHECK(g < 0 && w.bufS == 0);

  /* a long first wait then smooth play: not given up (the first wait is excused by the caller, as here) */
  sw_reset(&w);
  for (double t = 0; t < 25; t += 0.1)
    CHECK(!sw_tick(&w, 100 + t, 1, 1));
  g = run(&w, 130, 100, 0, 100, 0);
  CHECK(g < 0 && w.bufS == 0);

  /* not before 30 s are watched, however bad: 12 s of buffering in the first 15 s waits */
  sw_reset(&w);
  int early = 0;
  for (double t = 0; t < 15; t += 0.1)
    early |= sw_tick(&w, 100 + t, t < 12, 0);
  CHECK(!early);

  /* a long gap between two calls (the app busy) counts as one second at most */
  sw_reset(&w);
  sw_tick(&w, 100, 0, 0);
  sw_tick(&w, 160, 1, 0);
  CHECK(w.bufS <= SW_MAX_STEP_S + 1e-9);

  /* a good stream, then a bad network after the window: nothing */
  sw_reset(&w);
  g = run(&w, 100, 1000, 0, 320, 0);
  CHECK(g < 0 && w.done);
  CHECK(sw_tick(&w, 500, 1, 0) == 0);

  if (bad) {
    printf("%d failed\n", bad);
    return 1;
  }
  printf("stallwatch: ok\n");
  return 0;
}

/* The Siri Remote swipe to steps (core/swipe.c): a light swipe moves one item, a longer one more, a faster one more
   still, and nothing floods, doubles or runs on after a click. */
#include "core/swipe.h"
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c, ...)                     \
  do {                                    \
    if (!(c)) {                           \
      printf("FAIL line %d: ", __LINE__); \
      printf(__VA_ARGS__);                \
      printf("\n");                       \
      fails++;                            \
    }                                     \
  } while (0)

/* a stroke from (x0,y0) to (x1,y1) in `ms` milliseconds, `n` samples; then everything that comes out, taken at the
   frame rate until a second after the lift. Returns the steps; their sum in *sx, *sy; the time of the last in *last */
static int stroke(Swipe *s, float x0, float y0, float x1, float y1, unsigned ms, int n, unsigned t0, int *sx, int *sy,
                  unsigned *last, int lift) {
  int total = 0;
  *sx = *sy = 0;
  if (last)
    *last = 0;
  swipe_down(s, x0, y0, t0);
  unsigned t = t0;
  for (int i = 1; i <= n; i++) {
    t = t0 + ms * i / n;
    float f = (float)i / n;
    if (i == n && lift)
      swipe_up(s, x1, y1, t);
    else
      swipe_move(s, x0 + (x1 - x0) * f, y0 + (y1 - y0) * f, t);
    int dx, dy;
    while (swipe_take(s, t, &dx, &dy)) {
      *sx += dx;
      *sy += dy;
      total++;
      if (last)
        *last = t;
    }
  }
  for (unsigned u = t; u < t + 1500; u += 16) {
    int dx, dy;
    while (swipe_take(s, u, &dx, &dy)) {
      *sx += dx;
      *sy += dy;
      total++;
      if (last)
        *last = u;
    }
  }
  return total;
}

int main(void) {
  Swipe s;
  int sx, sy, n;
  unsigned last;

  /* a tap, a rest and a tremor are nothing */
  swipe_reset(&s);
  n = stroke(&s, .5f, .5f, .5f, .5f, 80, 1, 1000, &sx, &sy, &last, 1);
  CHECK(n == 0, "a tap made %d steps", n);
  n = stroke(&s, .5f, .5f, .53f, .52f, 300, 6, 5000, &sx, &sy, &last, 1);
  CHECK(n == 0, "a tremor made %d steps", n);

  /* a light, slow swipe to the right: one step to the right */
  n = stroke(&s, .4f, .5f, .52f, .5f, 400, 10, 10000, &sx, &sy, &last, 1);
  CHECK(n == 1 && sx == 1 && sy == 0, "light right: %d steps, %d,%d", n, sx, sy);
  n = stroke(&s, .5f, .6f, .5f, .48f, 400, 10, 20000, &sx, &sy, &last, 1);
  CHECK(n == 1 && sx == 0 && sy == -1, "light up: %d steps, %d,%d", n, sx, sy);
  n = stroke(&s, .5f, .4f, .39f, .4f, 400, 10, 30000, &sx, &sy, &last, 1);
  CHECK(n == 1 && sx == -1, "light left: %d steps, %d,%d", n, sx, sy);
  n = stroke(&s, .5f, .4f, .5f, .52f, 400, 10, 40000, &sx, &sy, &last, 1);
  CHECK(n == 1 && sy == 1, "light down: %d steps, %d,%d", n, sx, sy);

  /* a quick short flick, which stays short of a light swipe, still moves one */
  n = stroke(&s, .5f, .5f, .56f, .5f, 90, 3, 50000, &sx, &sy, &last, 1);
  CHECK(n == 1 && sx == 1, "flick: %d steps, %d,%d", n, sx, sy);
  /* the same short travel, slowly, is not a swipe */
  n = stroke(&s, .5f, .5f, .56f, .5f, 700, 8, 52000, &sx, &sy, &last, 1);
  CHECK(n == 0, "a slow short drift made %d steps", n);

  /* a long slow drag moves several, evenly; a faster one more */
  int slow, fast, rush;
  slow = stroke(&s, .1f, .5f, .9f, .5f, 3200, 64, 60000, &sx, &sy, &last, 1);
  CHECK(slow >= 3 && slow <= 7 && sx == slow, "slow drag: %d steps", slow);
  fast = stroke(&s, .1f, .5f, .9f, .5f, 700, 28, 70000, &sx, &sy, &last, 1);
  rush = stroke(&s, .1f, .5f, .9f, .5f, 180, 12, 80000, &sx, &sy, &last, 1);
  CHECK(fast > slow, "a faster drag moves more (%d vs %d)", fast, slow);
  CHECK(rush >= fast, "a rush moves at least as many (%d vs %d)", rush, fast);
  CHECK(rush <= 14, "a rush is capped (%d)", rush);

  /* no step closer than the gap, however fast */
  {
    swipe_reset(&s);
    swipe_down(&s, .1f, .5f, 100000);
    for (int i = 1; i <= 20; i++)
      swipe_move(&s, .1f + .04f * i, .5f, 100000 + 8 * i);
    unsigned prev = 0;
    int k = 0, dx, dy, bad = 0;
    for (unsigned t = 100160; t < 102500; t += 4)
      while (swipe_take(&s, t, &dx, &dy)) {
        if (prev && t - prev < SW_GAP_MS)
          bad++;
        prev = t;
        k++;
      }
    CHECK(k > 1 && bad == 0, "rate limit: %d steps, %d too close", k, bad);
    CHECK(k <= SW_MAX_QUEUE + 2, "queue bound: %d", k);
  }

  /* a swipe keeps its direction: a sideways one with some wobble up and down makes no vertical step */
  n = stroke(&s, .1f, .5f, .8f, .58f, 900, 30, 110000, &sx, &sy, &last, 1);
  CHECK(n >= 2 && sy == 0 && sx == n, "wobble: %d steps, %d,%d", n, sx, sy);
  n = stroke(&s, .5f, .1f, .57f, .8f, 900, 30, 120000, &sx, &sy, &last, 1);
  CHECK(n >= 2 && sx == 0 && sy == n, "vertical wobble: %d steps, %d,%d", n, sx, sy);

  /* going back: out and back the same distance ends where it began */
  {
    swipe_reset(&s);
    swipe_down(&s, .5f, .5f, 130000);
    int tot = 0, dx, dy;
    unsigned t = 130000;
    for (int i = 1; i <= 20; i++, t += 40) {
      swipe_move(&s, .5f + .02f * i, .5f, t);
      while (swipe_take(&s, t, &dx, &dy))
        tot += dx;
    }
    for (int i = 19; i >= 0; i--, t += 40) {
      swipe_move(&s, .5f + .02f * i, .5f, t);
      while (swipe_take(&s, t, &dx, &dy))
        tot += dx;
    }
    swipe_up(&s, .5f, .5f, t);
    for (unsigned u = t; u < t + 1500; u += 16)
      while (swipe_take(&s, u, &dx, &dy))
        tot += dx;
    CHECK(tot >= -1 && tot <= 1, "out and back ends %d from where it began", tot);
  }

  /* a click in the middle of a swipe drops the rest; the lift then makes nothing */
  {
    swipe_reset(&s);
    swipe_down(&s, .1f, .5f, 140000);
    int dx, dy, k = 0;
    for (int i = 1; i <= 10; i++)
      swipe_move(&s, .1f + .06f * i, .5f, 140000 + 10 * i);
    swipe_cancel(&s);
    for (int i = 11; i <= 14; i++)
      swipe_move(&s, .1f + .06f * i, .5f, 140000 + 10 * i);
    swipe_up(&s, .95f, .5f, 140200);
    for (unsigned t = 140200; t < 142000; t += 16)
      while (swipe_take(&s, t, &dx, &dy))
        k++;
    CHECK(k == 0, "after a click %d steps came", k);
    n = stroke(&s, .4f, .5f, .52f, .5f, 400, 10, 150000, &sx, &sy, &last, 1);
    CHECK(n == 1, "the next swipe works again (%d)", n);
  }

  /* a new touch stops the coasting of the last */
  {
    swipe_reset(&s);
    swipe_down(&s, .1f, .5f, 160000);
    for (int i = 1; i <= 12; i++)
      swipe_move(&s, .1f + .06f * i, .5f, 160000 + 12 * i);
    swipe_up(&s, .82f, .5f, 160150);
    swipe_down(&s, .5f, .5f, 160170);
    int dx, dy, k = 0;
    for (unsigned t = 160170; t < 162000; t += 16)
      while (swipe_take(&s, t, &dx, &dy))
        k++;
    CHECK(k == 0, "a new touch left %d steps queued", k);
  }

  /* a lift that is not at speed does not coast; a held finger (no move for a while) does not either */
  {
    int a = stroke(&s, .1f, .5f, .6f, .5f, 2000, 40, 170000, &sx, &sy, &last, 1);
    int b;
    swipe_reset(&s);
    swipe_down(&s, .1f, .5f, 180000);
    unsigned t = 180000;
    int dx, dy, k = 0;
    for (int i = 1; i <= 8; i++, t += 6) {
      swipe_move(&s, .1f + .08f * i, .5f, t);
      while (swipe_take(&s, t, &dx, &dy))
        k++;
    }
    swipe_up(&s, .74f, .5f, t + 400); /* it rested before lifting */
    b = k;
    for (unsigned u = t; u < t + 2500; u += 16)
      while (swipe_take(&s, u, &dx, &dy))
        k++;
    CHECK(a >= 2, "slow drag moves (%d)", a);
    CHECK(k - b <= SW_MAX_QUEUE, "rested lift: %d more", k - b);
  }

  /* a slow frame: SDL stamps the moves when it pumps them, so several arrive with the same time. The drag is as slow as
     the slow one above (800 ms per half width), but only every 8th sample is pumped, all stamped alike (1 ms apart):
     it must not count as a rush */
  {
    int dx, dy, k = 0, steady, i;
    unsigned t;
    steady = stroke(&s, .1f, .5f, .9f, .5f, 3200, 64, 90000, &sx, &sy, &last, 1);
    swipe_reset(&s);
    swipe_down(&s, .1f, .5f, 200000);
    for (i = 1; i <= 64; i++) {
      t = 200000 + 3200 * (i / 8 + (i % 8 ? 1 : 0)) / 8 + (i % 8); /* the pump's time, and a ms for each move in it */
      if (i == 64)
        swipe_up(&s, .1f + .8f * i / 64, .5f, t);
      else
        swipe_move(&s, .1f + .8f * i / 64, .5f, t);
      while (swipe_take(&s, t, &dx, &dy))
        k++;
    }
    for (unsigned u = t; u < t + 2000; u += 16)
      while (swipe_take(&s, u, &dx, &dy))
        k++;
    CHECK(k <= steady + 2, "slow frames: %d steps against %d steady", k, steady);
  }

  /* only the steps the page can see: left of the first step the queue is empty and take says so */
  swipe_reset(&s);
  {
    int dx = 9, dy = 9;
    CHECK(swipe_take(&s, 1, &dx, &dy) == 0 && dx == 0 && dy == 0, "an empty queue");
  }

  if (fails) {
    printf("%d FAILED\n", fails);
    return 1;
  }
  printf("swipe: all passed\n");
  return 0;
}

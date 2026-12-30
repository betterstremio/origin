/* the load watch: when the TV's player is given up on for a stream it never opens, and when it is left waiting */
#include "core/loadwatch.h"
#include <stdio.h>

static int bad;
#define CHECK(c)                                  \
  do {                                            \
    if (!(c)) {                                   \
      printf("FAIL line %d: %s\n", __LINE__, #c); \
      bad++;                                      \
    }                                             \
  } while (0)

/* one frame a tenth of a second; the buffer grows by `rate` seconds of film per second of waiting until `stopAt`;
   returns the second the wait ended at, or -1 */
static double run(LoadWatch *w, double t0, unsigned gen, double rate, double stopAt, double total) {
  for (double t = 0; t < total; t += 0.1) {
    double b = (t < stopAt ? t : stopAt) * rate;
    if (lw_tick(w, t0 + t, gen, b, 0))
      return t;
  }
  return -1;
}

int main(void) {
  LoadWatch w;
  double g;

  /* a link the TV never opens: nothing buffered, over after the stall time */
  lw_reset(&w);
  g = run(&w, 100, 1, 0, 0, 200);
  CHECK(g >= LW_STALL_S - 0.2 && g <= LW_STALL_S + 0.2);

  /* a start that keeps filling is left alone until the ceiling */
  lw_reset(&w);
  g = run(&w, 100, 1, 1, 1e9, 200);
  CHECK(g >= LW_MAX_S - 0.2 && g <= LW_MAX_S + 0.2);

  /* a buffer that grows for 20 s and then stops: the stall time counts from its last growth */
  lw_reset(&w);
  g = run(&w, 100, 1, 1, 20, 200);
  CHECK(g >= 20 + LW_STALL_S - 0.2 && g <= 20 + LW_STALL_S + 0.7);

  /* a slow start that is quick enough to answer inside the stall time: never over */
  lw_reset(&w);
  CHECK(run(&w, 100, 1, 0, 0, LW_STALL_S - 1) < 0);

  /* an excused moment (a pause) starts the wait over */
  lw_reset(&w);
  CHECK(run(&w, 100, 1, 0, 0, 25) < 0);
  CHECK(!lw_tick(&w, 200, 1, 0, 1));
  CHECK(run(&w, 300, 1, 0, 0, 25) < 0);

  /* a new load (the other address) starts the wait over, buffered or not */
  lw_reset(&w);
  CHECK(run(&w, 100, 1, 0, 0, 25) < 0);
  CHECK(!lw_tick(&w, 126, 2, 0, 0));
  g = run(&w, 126.1, 2, 0, 0, 100);
  CHECK(g >= LW_STALL_S - 0.5 && g <= LW_STALL_S + 0.2);

  /* growth of half a second or less is no progress (a counter that jitters) */
  lw_reset(&w);
  CHECK(!lw_tick(&w, 100, 1, 10, 0));
  CHECK(lw_tick(&w, 100 + LW_STALL_S, 1, 10.4, 0));

  /* the viewer's own wait: off unless a number of seconds was chosen, and a minute at least for what is found first */
  CHECK(lw_choice(NULL, 0) == 0 && lw_choice("", 0) == 0 && lw_choice("0", 0) == 0 && lw_choice("0", 1) == 0);
  CHECK(lw_choice("false", 0) == 0 && lw_choice("-10", 0) == 0 && lw_choice("99999", 0) == 0);
  CHECK(lw_choice("10", 0) == 10 && lw_choice("60", 0) == 60);
  CHECK(lw_choice("10", 1) == LW_FIND_S && lw_choice("60", 1) == 60 && lw_choice("120", 1) == 120);

  /* ... counted down to 0 when nothing comes */
  lw_reset(&w);
  CHECK(lw_left(&w, 100, 0, 0, 0, 10, 30) == 10);
  CHECK(lw_left(&w, 104, 0, 0, 0, 10, 30) == 6);
  CHECK(lw_left(&w, 109.5, 0, 0, 0, 10, 30) == 0.5);
  CHECK(lw_left(&w, 110, 0, 0, 0, 10, 30) <= 0);

  /* ... from the start again as the buffer grows, three times as long at most */
  lw_reset(&w);
  lw_left(&w, 100, 0, 0, 0, 10, 30);
  CHECK(lw_left(&w, 109, 0, 2, 0, 10, 30) == 10);
  CHECK(lw_left(&w, 118, 0, 4, 0, 10, 30) == 10);
  CHECK(lw_left(&w, 127, 0, 6, 0, 10, 30) == 3);
  CHECK(lw_left(&w, 130, 0, 8, 0, 10, 30) <= 0);

  /* ... and from the start after a pause or time away */
  lw_reset(&w);
  lw_left(&w, 100, 0, 0, 0, 10, 30);
  CHECK(lw_left(&w, 400, 0, 0, 1, 10, 30) == 10);
  CHECK(lw_left(&w, 401, 0, 0, 0, 10, 30) == 10);

  /* the countdown shows for the last 10 s, for the last half of a short wait, in whole seconds from the top */
  CHECK(lw_say(31, 60) == 0 && lw_say(10.1, 60) == 0 && lw_say(10, 60) == 10 && lw_say(9.2, 60) == 10);
  CHECK(lw_say(5.1, 10) == 0 && lw_say(5, 10) == 5 && lw_say(0.1, 10) == 1);
  CHECK(lw_say(0, 10) == 0 && lw_say(-3, 10) == 0);

  if (bad) {
    printf("%d failed\n", bad);
    return 1;
  }
  printf("loadwatch: ok\n");
  return 0;
}

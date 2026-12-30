/* A film that can only be read from its beginning falls back there by itself after a break: when that is so, and when a
   clock that goes back is only a seek (src/core/onlystart.h) */
#include "core/onlystart.h"
#include <stdio.h>
static int bad;
static void is(const char *what, double got, double want) {
  if (got != want) {
    printf("FAIL %s: %.1f, not %.1f\n", what, got, want);
    bad = 1;
  }
}
static OnlyStart play(int only, double to, unsigned *ms) {
  OnlyStart o = { .only = only };
  for (double t = 0; t <= to; t += 0.5, *ms += 500)
    ons_time(&o, t, *ms);
  return o;
}
int main(void) {
  unsigned ms = 1000;
  OnlyStart o = play(1, 46, &ms);
  is("plays on", ons_fell(&o), 0);
  ons_time(&o, 4, ms);
  is("back at its beginning", ons_fell(&o), 46);
  is("told once", ons_fell(&o), 0);
  ons_time(&o, 4.5, ms += 500);
  is("on from there", ons_fell(&o), 0);

  o = play(1, 46, &ms);
  ons_time(&o, 44.5, ms);
  is("a clock that wanders", ons_fell(&o), 0);

  o = play(0, 46, &ms);
  ons_time(&o, 4, ms);
  is("a stream that can be sought", ons_fell(&o), 0);

  o = play(1, 46, &ms); /* back in what the player still holds */
  ons_seek(&o, ms);
  ons_time(&o, 20, ms);
  is("the viewer's jump", ons_fell(&o), 0);
  o = play(1, 46, &ms);
  ons_seek(&o, ms);
  ons_time(&o, 46.5, ms += 200); /* (the old clock once more) */
  ons_time(&o, 20, ms += 700);
  is("a jump whose clock comes late", ons_fell(&o), 0);
  ons_time(&o, 30, ms += 10000);
  ons_time(&o, 2, ms += 10);
  is("a fall well after a jump", ons_fell(&o), 30);

  ms = 0xffffff00u; /* the milliseconds begin again after 49 days */
  o = (OnlyStart){ .only = 1, .t = 46 };
  ons_seek(&o, ms);
  ons_time(&o, 20, ms + 600);
  is("a jump as the milliseconds begin again", ons_fell(&o), 0);

  ms = 1000; /* a live stream listed as a film, whose clock is set back to somewhere in the middle */
  o = play(1, 46, &ms);
  ons_time(&o, 30, ms);
  is("a clock set back to the middle", ons_fell(&o), 0);

  /* the end that is not told */
  o = play(1, 215, &ms);
  is("just there", ons_over(&o, 1, 1, 215, ms), 0);
  is("stands 2 s", ons_over(&o, 1, 1, 215, ms + 2000), 0);
  is("stands 3 s", ons_over(&o, 1, 1, 215, ms + 3000), 1);
  is("over it stays", ons_over(&o, 1, 1, 215, ms + 3010), 1);
  ons_seek(&o, ms + 4000);
  ons_time(&o, 100, ms + 4100);
  is("a jump back", ons_over(&o, 1, 1, 215, ms + 4100), 0);
  is("stands far from the end", ons_over(&o, 1, 1, 215, ms + 9000), 0);
  o = play(1, 215, &ms);
  ons_over(&o, 1, 1, 215, ms);
  is("paused there", ons_over(&o, 0, 1, 215, ms + 5000), 0);
  is("and on", ons_over(&o, 1, 1, 215, ms + 6000), 0);
  is("not all of it read", ons_over(&o, 1, 0, 215, ms + 20000), 0);
  o = play(0, 215, &ms);
  ons_over(&o, 1, 1, 215, ms);
  is("a stream that can be sought tells its end", ons_over(&o, 1, 1, 215, ms + 9000), 0);
  puts(bad ? "onlystart: FAILED" : "onlystart: ok");
  return bad;
}

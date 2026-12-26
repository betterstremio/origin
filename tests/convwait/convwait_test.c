/* A converted stream with no picture is given up after 25 s, or 15 s where the TV once refused its kind. A seek in a
   file without an index loads the stream again: that wait is its own. The player here is webOS's: no picture from the
   load until it comes, and none while paused. */
#include "core/video.h"
#include <assert.h>
#include <stdio.h>

static struct {
  int failed;
  struct {
    int conv, forced;
    double convT0;
  } dts;
  struct {
    int on;
    unsigned clkGen;
  } r81;
} P;
static double clk, pictureAt;
static unsigned gen;
static int pausing;
static double now_(void) {
  return clk;
}
int video_live(void) {
  return clk >= pictureAt;
}
int video_pause_intent(void) {
  return pausing;
}
unsigned video_load_generation(void) {
  return gen;
}
int video_audio_unsupported(void) {
  return 0;
}
#include "conv_watch.inc"
static int gives_up(void) {
  VidState vs = video_live() ? VID_PLAYING : VID_LOADING;
#include "conv_giveup.inc"
  return 1;
}
return 0;
}
static void load(double picture) { /* a load, with its first picture that many seconds later */
  gen++;
  pictureAt = clk + picture;
}
/* frames for so many seconds; when it was given up, seconds from now, else -1 */
static double run(double secs) {
  double t0 = clk;
  for (; clk < t0 + secs; clk += 0.1) {
    conv_watch();
    if (gives_up())
      return clk - t0;
  }
  return -1;
}
static void film(int r81, int forced) {
  P.dts.conv = 2;
  P.dts.forced = forced;
  P.dts.convT0 = clk;
  P.r81.on = r81;
  P.r81.clkGen = 0;
  pausing = 0;
}

int main(void) {
  clk = 100;
  for (int r81 = 0; r81 < 2; r81++) {
    film(r81, 0);
    load(1000); /* no picture at all */
    double t = run(60);
    assert(t > 24.9 && t < 25.3);

    film(r81, 0);
    load(4);
    assert(run(600) < 0);
    load(6); /* a seek ten minutes in */
    assert(run(60) < 0);
    load(1000); /* and one whose picture never comes */
    t = run(60);
    assert(t > 24.9 && t < 25.3);

    film(r81, 0);
    load(4);
    assert(run(60) < 0);
    pausing = 1; /* a seek, then a pause before its picture */
    load(1000);
    assert(run(300) < 0);
    pausing = 0;
    t = run(60);
    assert(t > 24.9 && t < 25.3);
  }
  film(0, 1);
  load(1000);
  double t = run(60);
  assert(t > 14.9 && t < 15.3);

  film(0, 0); /* a player that loads again and again without a picture is still given up */
  double t0 = clk;
  int out = 0;
  while (!out && clk < t0 + 100) {
    load(1000);
    out = run(5) >= 0;
  }
  assert(out && clk - t0 < 25.3);
  puts("converted stream: the wait for a picture OK");
  return 0;
}

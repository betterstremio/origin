#include "core/seekpreview.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c) ((c) ? 0 : (fails++, fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c)))
static unsigned char pic[SP_BYTES];
static void fill(int x0, int y0, int x1, int y1, int v) {
  for (int y = y0; y < y1; y++)
    memset(pic + (y * SP_WIDTH + x0) * 3, v, (size_t)(x1 - x0) * 3);
}
static void scene(int x0, int y0, int x1, int y1, int v) { /* a picture lit there alone */
  memset(pic, 6, sizeof pic); /* (black is seldom quite 0) */
  fill(x0, y0, x1, y1, v);
}
static int near(float a, double b) {
  return fabs(a - b) < 0.011;
}
int main(void) {
  float high, side;
  SpBars b = { 0 };
  CHECK(!sp_bars_of(NULL, 1920, 1080, &high, &side) && !sp_bars_of(&b, 1920, 1080, &high, &side));
  /* a cinema film (2.39) in a 1920x1080 file: 138 lines above and below */
  for (int i = 0; i < SP_BARS_N; i++) {
    CHECK(!sp_bars_of(&b, 1920, 1080, &high, &side));
    scene(0, 14, 192, 94, 90 + i);
    sp_bars_add(&b, pic);
  }
  CHECK(sp_bars_of(&b, 1920, 1080, &high, &side) && near(high, 138 / 1080.0) && side == 0);
  CHECK(!sp_bars_of(&b, 0, 0, &high, &side));
  /* dark scenes say nothing, and do not stand in the way */
  SpBars d = b;
  scene(80, 50, 110, 60, 200);
  sp_bars_add(&d, pic);
  CHECK(d.n == b.n && d.seen == b.seen + 1 && d.y0 == b.y0 && d.x0 == b.x0);
  /* one scene that fills the frame, or words in the lower bar: that much is no bar */
  d = b;
  scene(0, 0, 192, 108, 120);
  sp_bars_add(&d, pic);
  CHECK(sp_bars_of(&d, 1920, 1080, &high, &side) && high == 0 && side == 0);
  d = b;
  scene(0, 14, 192, 94, 90);
  fill(60, 98, 130, 101, 230);
  sp_bars_add(&d, pic);
  CHECK(sp_bars_of(&d, 1920, 1080, &high, &side) && near(high, 7 / 108.0));
  /* an old series (4:3) in a wide file: bars at the sides */
  memset(&d, 0, sizeof d);
  for (int i = 0; i < SP_BARS_N; i++) {
    scene(24, 0, 168, 108, 70);
    sp_bars_add(&d, pic);
  }
  CHECK(sp_bars_of(&d, 1920, 1080, &high, &side) && high == 0 && near(side, .125));
  /* a wide film in a 4:3 file: the small picture has black of its own at the sides, which is not the film's */
  memset(&d, 0, sizeof d);
  for (int i = 0; i < SP_BARS_N; i++) {
    scene(24, 13, 168, 95, 70);
    sp_bars_add(&d, pic);
  }
  CHECK(sp_bars_of(&d, 640, 480, &high, &side) && near(high, .125) && side == 0);
  /* a file cut to the film's own shape (1920x800) has no bars, though the small picture does; nor has 1920x1072 */
  memset(&d, 0, sizeof d);
  for (int i = 0; i < SP_BARS_N; i++) {
    scene(0, 14, 192, 94, 70);
    sp_bars_add(&d, pic);
  }
  CHECK(sp_bars_of(&d, 1920, 800, &high, &side) && high == 0 && side == 0);
  memset(&d, 0, sizeof d);
  for (int i = 0; i < SP_BARS_N; i++) {
    scene(1, 1, 191, 107, 70);
    sp_bars_add(&d, pic);
  }
  CHECK(sp_bars_of(&d, 1920, 1080, &high, &side) && high == 0 && side == 0);
  /* bars of two heights: the lower one counts */
  memset(&d, 0, sizeof d);
  for (int i = 0; i < SP_BARS_N; i++) {
    scene(0, 8, 192, 90, 70);
    sp_bars_add(&d, pic);
  }
  CHECK(sp_bars_of(&d, 1920, 1080, &high, &side) && near(high, 8 / 108.0));
  /* a film dark from end to end: never sure */
  memset(&d, 0, sizeof d);
  for (int i = 0; i < 40; i++) {
    scene(40, 40, 60, 60, 70);
    sp_bars_add(&d, pic);
  }
  CHECK(!sp_bars_of(&d, 1920, 1080, &high, &side) && d.seen == 40);
  if (fails)
    fprintf(stderr, "%d check(s) failed\n", fails);
  else
    puts("blackbars: all checks passed");
  return fails != 0;
}

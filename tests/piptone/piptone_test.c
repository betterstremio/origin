/* The picture in picture window's HDR to SDR mapping (src/platform/ios/pip_tone.c). */
#include "platform/ios/pip_tone.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int one(int r, int g, int b, uint8_t o[4]) {
  o[0] = (uint8_t)b;
  o[1] = (uint8_t)g;
  o[2] = (uint8_t)r;
  o[3] = 255;
  pip_tone(o, 1, 1, 4);
  return o[2];
}
int main(void) {
  uint8_t p[4];
  pip_tone_init(PIP_SDR);
  one(12, 200, 77, p);
  assert(p[2] == 12 && p[1] == 200 && p[0] == 77);
  for (int kind = PIP_PQ; kind <= PIP_HLG; kind++) {
    pip_tone_init(kind);
    int was = -1;
    for (int i = 0; i < 256; i++) { /* greys: grey still, never darker than the one before, black to white */
      int v = one(i, i, i, p);
      assert(abs(p[0] - v) <= 1 && abs(p[1] - v) <= 1 && p[3] == 255);
      assert(v >= was);
      was = v;
    }
    assert(was == 255 && one(0, 0, 0, p) == 0);
    one(255, 0, 0, p); /* a full BT.2020 red is a full red here, not wrapped round */
    assert(p[2] == 255 && p[1] == 0 && p[0] == 0);
  }
  pip_tone_init(PIP_PQ);
  int v = one(128, 128, 128, p); /* PQ 0.502 is 93.5 nits: 0.46 of a 203-nit white, 179 in SDR */
  assert(v >= 177 && v <= 181);
  assert(one(192, 192, 192, p) == 255); /* 1000 nits (0.752): the screen's white */
  assert((v = one(148, 148, 148, p)) > 215 && v < 245); /* 203 nits: bright, with room left above it */
  pip_tone_init(PIP_HLG);
  assert((v = one(191, 191, 191, p)) > 215 && v < 245); /* HLG's 75 % is the same white */
  uint8_t buf[2 * 16];
  memset(buf, 200, sizeof buf); /* two rows of two pixels, eight bytes of padding after each */
  pip_tone(buf, 2, 2, 16);
  assert(buf[0] != 200 && buf[16 + 4] != 200 && buf[8] == 200 && buf[31] == 200);
  static uint8_t pic[540 * 960 * 4];
  for (size_t i = 0; i < sizeof pic; i++)
    pic[i] = (uint8_t)(rand() & 191);
  clock_t t = clock();
  pip_tone(pic, 960, 540, 960 * 4);
  printf("picture in picture tone mapping OK (%.1f ms a picture here)\n",
         (double)(clock() - t) * 1000 / CLOCKS_PER_SEC);
  return 0;
}

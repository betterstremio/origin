/* HDR to SDR for the picture in picture window (pip_tone.h): BT.2020 PQ or HLG numbers, 8 bits, to BT.709 SDR ones. The
   bright parts are rolled off with the curve of BT.2390, as in the app's own picture, for a film graded at 1000 nits
   and a screen whose white is 203; darker parts keep their light */
#include "platform/ios/pip_tone.h"
#include <math.h>

#define PEAK 1000.0
#define WHITE 203.0
#define N 4096
static int on;
static float lin[256]; /* a number to light, 1: the screen's white */
static float gain[256]; /* what a pixel's light is multiplied by, for the number of its brightest channel */
static uint8_t out[N + 1]; /* light on the screen to a number, by its root */

static double pq_light(double v) {
  double p = pow(v, 1 / 78.84375);
  return 10000 * pow(fmax(p - 0.8359375, 0) / (18.8515625 - 18.6875 * p), 1 / 0.1593017578125);
}
static double pq_code(double nits) {
  double p = pow(nits / 10000, 0.1593017578125);
  return pow((0.8359375 + 18.8515625 * p) / (1 + 18.6875 * p), 78.84375);
}
static double hlg_light(double v) { /* the scene's light, then the screen's (its 1.2 power, taken by channel) */
  double e = v <= 0.5 ? v * v / 3 : (exp((v - 0.55991073) / 0.17883277) + 0.28466892) / 12;
  return PEAK * pow(e, 1.2);
}
static double rolled(double nits) { /* BT.2390, section 5.4.1 */
  double top = pq_code(PEAK), e = pq_code(nits) / top, m = pq_code(WHITE) / top, k = 1.5 * m - 0.5;
  if (e > k) {
    double t = (e - k) / (1 - k), t2 = t * t, t3 = t2 * t;
    e = (2 * t3 - 3 * t2 + 1) * k + (t3 - 2 * t2 + t) * (1 - k) + (-2 * t3 + 3 * t2) * m;
  }
  return pq_light(e * top);
}
void pip_tone_init(int kind) {
  on = kind != PIP_SDR;
  if (!on)
    return;
  for (int i = 0; i < 256; i++) {
    double l = fmin(kind == PIP_PQ ? pq_light(i / 255.0) : hlg_light(i / 255.0), PEAK);
    lin[i] = (float)(l / WHITE);
    gain[i] = i && l > 0 ? (float)(rolled(l) / l) : 1;
  }
  for (int i = 0; i <= N; i++)
    out[i] = (uint8_t)(255 * pow((double)i / N, 2 / 2.2) + 0.5);
}
/* light to its place in out[], for a row: plain arithmetic the compiler does four numbers at a time */
static void places(float *l, int w) {
  for (int i = 0; i < w; i++) {
    float v = l[i] < 0 ? 0 : l[i] > 1 ? 1 : l[i];
    l[i] = sqrtf(v) * N + 0.5f;
  }
}
void pip_tone(uint8_t *p, int w, int h, size_t stride) {
  float r[1024], g[1024], b[1024];
  if (!on || w > 1024)
    return;
  for (; h > 0; h--, p += stride) {
    for (int i = 0; i < w; i++) {
      const uint8_t *q = p + 4 * i;
      int m = q[0] > q[1] ? q[0] : q[1];
      float k = gain[m > q[2] ? m : q[2]];
      b[i] = lin[q[0]] * k;
      g[i] = lin[q[1]] * k;
      r[i] = lin[q[2]] * k;
    }
    for (int i = 0; i < w; i++) {
      float x = r[i], y = g[i], z = b[i];
      r[i] = 1.6605f * x - 0.5876f * y - 0.0728f * z;
      g[i] = -0.1246f * x + 1.1329f * y - 0.0083f * z;
      b[i] = -0.0182f * x - 0.1006f * y + 1.1187f * z;
    }
    places(r, w);
    places(g, w);
    places(b, w);
    for (int i = 0; i < w; i++) {
      uint8_t *q = p + 4 * i;
      q[0] = out[(int)b[i]];
      q[1] = out[(int)g[i]];
      q[2] = out[(int)r[i]];
    }
  }
}

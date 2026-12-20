#include "core/framestep.h"
#include <math.h>
#include <string.h>

/* the faster screens: 60 Hz and slower are the pacer's own period */
static const float FAST_HZ[] = { 90, 120, 144 };

static int near_ms(float a, float b) {
  return fabsf(a - b) < b * 0.06f;
}

int frame_step_note(FrameStep *f, float ms, float period) {
  if (ms <= 0)
    return 0;
  f->iv[f->i] = ms;
  f->i = (f->i + 1) % FS_N;
  if (f->n < FS_N)
    f->n++;
  if (f->n < FS_N)
    return 0;
  float s[FS_N];
  memcpy(s, f->iv, sizeof s);
  for (int i = 1; i < FS_N; i++) {
    float x = s[i];
    int j = i - 1;
    while (j >= 0 && s[j] > x) {
      s[j + 1] = s[j];
      j--;
    }
    s[j + 1] = x;
  }
  float q = s[FS_N / 4], was = f->screen;
  for (int i = 0; i < (int)(sizeof FAST_HZ / sizeof *FAST_HZ); i++)
    if (near_ms(q, 1000.0f / FAST_HZ[i]))
      f->screen = 1000.0f / FAST_HZ[i];
  if (near_ms(q, period))
    f->screen = 0; /* (the pacer's own rate: a screen back at 60, or a 120 Hz one whose every frame waits two) */
  return f->screen != was;
}

float frame_step_period(const FrameStep *f, float period) {
  return f->screen > 0 && f->screen < period * 0.94f ? f->screen : period;
}

float frame_step(const FrameStep *f, float dt, float period) {
  float p = frame_step_period(f, period);
  if (dt > p * 0.5f && dt < p * 1.5f)
    dt = p;
  else if (dt > period * 3)
    dt = period * 3;
  return dt;
}

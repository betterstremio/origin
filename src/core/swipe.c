#include "core/swipe.h"
#include <math.h>
#include <string.h>

/* every number is in widths of the touch surface (the speed, per second); chosen by feel and reasoned from the
   surface's size, not measured on a remote */
#define DEAD 0.05f /* less than this is a rest or a tremor: no direction yet */
#define FIRST 0.09f /* the travel of a light swipe that already moves one item */
#define PITCH 0.17f /* travel for each further item, at a slow drag */
#define PITCH_MIN 0.065f /* ... however fast */
#define V_SLOW 0.6f /* below this speed the pitch stays at PITCH */
#define V_SCALE 1.1f /* each this much more speed shortens the pitch by one more PITCH's worth, up to PITCH_MIN */
#define FLICK_MS 280 /* a short swipe that quick still counts, though it fell short of FIRST */
#define FLICK_MIN 0.05f
#define COAST_V 2.2f /* a lift this fast keeps going: one step more, and one for each COAST_STEP of speed after it */
#define COAST_STEP 1.3f
#define COAST_MAX 2
#define GESTURE_MAX 14 /* steps one swipe can make, so a stroke across the whole surface does not run a page away */
#define SPEED_MIN_MS \
  30 /* a stretch shorter than this gives no speed (a slow frame delivers moves with ~0 ms between them) */
#define LIFT_FRESH_MS 90 /* the speed counts as the lift's only if the finger moved this recently */

void swipe_reset(Swipe *s) {
  memset(s, 0, sizeof *s);
}
static void queue(Swipe *s, int dir, int n) {
  if (s->qn && s->qdir != dir)
    s->qn = 0;
  s->qdir = dir;
  while (n-- > 0 && s->qn < SW_MAX_QUEUE && s->steps < GESTURE_MAX) {
    s->qn++;
    s->steps++;
  }
}
void swipe_down(Swipe *s, float x, float y, unsigned ms) {
  unsigned lo = s->lastOut;
  int ho = s->hasOut;
  swipe_reset(s); /* a new touch also stops what the last one was still going to do */
  s->lastOut = lo;
  s->hasOut = ho;
  s->down = 1;
  s->x0 = s->lx = x;
  s->y0 = s->ly = y;
  s->t0 = s->lt = ms;
}
static float pitch_at(float v) {
  float p = PITCH;
  if (v > V_SLOW)
    p = PITCH / (1 + (v - V_SLOW) / V_SCALE);
  return p < PITCH_MIN ? PITCH_MIN : p;
}
void swipe_move(Swipe *s, float x, float y, unsigned ms) {
  if (!s->down || s->dead)
    return;
  float dx = x - s->lx, dy = y - s->ly;
  s->lx = x;
  s->ly = y;
  s->lt = ms;
  if (!s->axis) {
    float tx = x - s->x0, ty = y - s->y0;
    if (fabsf(tx) < DEAD && fabsf(ty) < DEAD)
      return;
    s->axis = fabsf(tx) >= fabsf(ty) ? 1 : 2;
    s->mp = s->axis == 1 ? s->x0 : s->y0;
    s->mt = s->t0;
    s->acc = s->axis == 1 ? tx : ty; /* what travelled while it was still deciding counts */
    s->speed = 0;
  } else
    s->acc += s->axis == 1 ? dx : dy;
  /* the speed is the travel over the whole stretch since the last step (or the start), not per sample: SDL stamps an
     event when it is pumped, so after a slow frame several moves share one time and a per-sample speed would soar */
  float pos = s->axis == 1 ? x : y;
  unsigned span = ms - s->mt;
  if (span >= SPEED_MIN_MS)
    s->speed = fabsf(pos - s->mp) / ((float)(span > 400 ? 400 : span) / 1000.0f);
  int dir = s->acc < 0 ? -1 : 1;
  float need = s->steps ? pitch_at(s->speed) : FIRST;
  int n = 0;
  float a = fabsf(s->acc);
  while (a >= need) {
    a -= need;
    n++;
    need = pitch_at(s->speed);
  }
  if (n) {
    s->acc = dir * a;
    queue(s, dir, n);
    s->mp = pos; /* the next stretch begins here */
    s->mt = ms;
  }
}
void swipe_up(Swipe *s, float x, float y, unsigned ms) {
  if (!s->down)
    return;
  int dead = s->dead;
  swipe_move(s, x, y, ms);
  s->down = 0;
  if (dead || !s->axis)
    return;
  float along = fabsf(s->axis == 1 ? s->lx - s->x0 : s->ly - s->y0);
  int dir = (s->axis == 1 ? s->lx - s->x0 : s->ly - s->y0) < 0 ? -1 : 1;
  if (!s->steps) { /* short of a light swipe: a quick flick still moves one */
    if (along >= FLICK_MIN && ms - s->t0 <= FLICK_MS)
      queue(s, dir, 1);
    return;
  }
  if (ms - s->lt <= LIFT_FRESH_MS && s->speed >= COAST_V && (s->acc < 0 ? -1 : 1) == dir) {
    int more = 1 + (int)((s->speed - COAST_V) / COAST_STEP);
    queue(s, dir, more > COAST_MAX ? COAST_MAX : more);
  }
}
void swipe_cancel(Swipe *s) {
  s->qn = 0;
  s->dead = 1;
  s->acc = 0;
}
int swipe_take(Swipe *s, unsigned ms, int *dx, int *dy) {
  *dx = *dy = 0;
  if (!s->qn)
    return 0;
  if (s->hasOut && ms - s->lastOut < SW_GAP_MS)
    return 0;
  s->qn--;
  s->lastOut = ms;
  s->hasOut = 1;
  if (s->axis == 1)
    *dx = s->qdir;
  else
    *dy = s->qdir;
  return 1;
}

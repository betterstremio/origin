#pragma once
#include <math.h>
/* The wheel over a desktop's film as its volume (screens/player.c), in whole percent. A wheel's notch is 1 and moves
   VW_NOTCH; a trackpad sends many small parts of one (fine: VW_FINE each), which add up here and change the volume
   only as they make a whole percent, so a swipe moves it in proportion to its travel instead of at least 1 for every
   event it sends. A pause of VW_GAP_S or a turn the other way starts afresh; a mostly sideways movement is not the
   volume's. Pure arithmetic: the caller passes the time. */
#define VW_NOTCH 5.0f
#define VW_FINE 1.0f
#define VW_GAP_S 0.4

typedef struct {
  float acc; /* percent not yet handed out (signed: up is +) */
  double at; /* the time of the last movement */
} VolWheel;

/* one wheel event: the percent to add to the volume now (0 for most of a trackpad's events) */
static inline int vw_turn(VolWheel *w, float dx, float dy, int fine, double now) {
  if (now - w->at > VW_GAP_S)
    w->acc = 0;
  w->at = now;
  if (!dy || fabsf(dx) > fabsf(dy))
    return 0;
  if ((dy > 0 && w->acc < 0) || (dy < 0 && w->acc > 0))
    w->acc = 0;
  w->acc += dy * (fine ? VW_FINE : VW_NOTCH);
  int n = (int)(w->acc + (w->acc > 0 ? 0.001f : -0.001f)); /* (0.1 ten times is 0.99999) */
  w->acc -= (float)n;
  return n;
}

/* Whether a converted stream (the local one of core/hproxy.c) is stalling the TV's player so much that the original
   stream is the better way to play the film (#77: a UHD remux converted on a TV that cannot make it fast enough).
   Pure arithmetic with no clock of its own: the player passes the time and what it sees every frame.

   It watches the first SW_WATCH_S seconds the picture is up (a converter that cannot keep up shows from the start; a
   network that drops an hour in is not the converter's, and the original stream would not mend it). Time that
   something else explains (a seek on its way, a pause, the first wait of a load) is left out. It says "give up" once,
   when at least SW_MIN_BUF_S seconds were spent buffering and they are at least SW_FRACTION of the time watched,
   after SW_MIN_WATCH_S seconds of watching. */
#ifndef SB_STALLWATCH_H
#define SB_STALLWATCH_H
#include <string.h>

#define SW_WATCH_S 300.0
#define SW_MIN_WATCH_S 30.0
#define SW_MIN_BUF_S 10.0
#define SW_FRACTION 0.2
#define SW_MAX_STEP_S 1.0 /* a longer gap between two calls is the app being busy, not the film */

typedef struct {
  double last; /* the time of the previous call, 0 none */
  double bufS, playS; /* seconds spent buffering / playing, of the time watched */
  int nStalls, was; /* separate buffering spells; whether the last call was one */
  int done; /* the watch is over (it asked to give up, or its window ended) */
} StallWatch;

static inline void sw_reset(StallWatch *w) {
  memset(w, 0, sizeof *w);
}
/* One call per frame. buffering: the TV's player says it is buffering; excused: something else explains a wait or a
   standstill (a seek, a pause, the picture not up yet). Returns 1 once, when the stream should be given up */
static inline int sw_tick(StallWatch *w, double now, int buffering, int excused) {
  double dt = w->last > 0 ? now - w->last : 0;
  w->last = now;
  if (w->done)
    return 0;
  if (dt > SW_MAX_STEP_S)
    dt = SW_MAX_STEP_S;
  if (dt < 0)
    dt = 0;
  if (excused) {
    w->was = 0;
    return 0;
  }
  if (buffering) {
    w->bufS += dt;
    if (!w->was)
      w->nStalls++;
  } else
    w->playS += dt;
  w->was = buffering;
  double seen = w->bufS + w->playS;
  if (seen >= SW_MIN_WATCH_S && w->bufS >= SW_MIN_BUF_S && w->bufS >= SW_FRACTION * seen) {
    w->done = 1;
    return 1;
  }
  if (seen >= SW_WATCH_S)
    w->done = 1;
  return 0;
}
#endif

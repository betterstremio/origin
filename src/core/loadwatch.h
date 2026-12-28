/* Whether the TV's player is ever going to show the picture of a stream it was asked to load (webOS: a link it never
   opens leaves the loading ring turning for ever, with no error to act on). Pure arithmetic with no clock of its own:
   the player passes the time and what it sees every frame.

   The wait is over when there is no picture and, for LW_STALL_S seconds, nothing more has been buffered; a start that
   keeps filling is left alone, up to LW_MAX_S seconds. Each new load starts the wait afresh, and so does a moment
   that excuses it (a pause, a conversion running, the player not started).

   The same wait, with the viewer's own time, is Settings > Playback > "Next source if it does not start" (all
   platforms): lw_choice reads it, lw_left counts it down. */
#ifndef SB_LOADWATCH_H
#define SB_LOADWATCH_H
#include <stdlib.h>
#include <string.h>

#define LW_STALL_S 30.0
#define LW_MAX_S 90.0
#define LW_PROGRESS_S 0.5 /* more buffered than this counts as progress */

typedef struct {
  double t0, bufAt, buf; /* when this load's wait began; when the buffer last grew; how far it had grown (0: no wait) */
  unsigned gen; /* the load the wait is counted for */
} LoadWatch;

static inline void lw_reset(LoadWatch *w) {
  memset(w, 0, sizeof *w);
}
/* One call per frame while the stream has no picture. gen: changes with every load; buffered: how far the TV's player
   has buffered; excused: something else explains the wait. Returns the seconds left before the wait is over (0 or less:
   it is), for a wait of stall seconds with nothing more buffered and of max in all */
static inline double lw_left(LoadWatch *w, double now, unsigned gen, double buffered, int excused, double stall,
                             double max) {
  if (excused) {
    lw_reset(w);
    return stall;
  }
  if (!w->t0 || gen != w->gen) {
    w->t0 = w->bufAt = now;
    w->buf = buffered;
    w->gen = gen;
    return stall;
  }
  if (buffered > w->buf + LW_PROGRESS_S) {
    w->buf = buffered;
    w->bufAt = now;
  }
  double a = stall - (now - w->bufAt), b = max - (now - w->t0);
  return a < b ? a : b;
}
/* the TV's own: 1 when the wait is over (and keeps returning 1) */
static inline int lw_tick(LoadWatch *w, double now, unsigned gen, double buffered, int excused) {
  return lw_left(w, now, gen, buffered, excused, LW_STALL_S, LW_MAX_S) <= 0;
}

#define LW_FIND_S 60.0 /* P2P, Usenet: finding the peers or the parts is part of the start, so a minute at least */
#define LW_FILL 3 /* a start that keeps filling is left alone for this many times the chosen wait */
#define LW_SAY_S 10.0 /* the countdown is shown for the last seconds of the wait, for half of a short one */
/* the seconds the viewer chose to wait ("0", nothing or nonsense: for ever, 0), for a stream that has to be found first
   (P2P, Usenet) or not */
static inline double lw_choice(const char *set, int found) {
  int s = set ? atoi(set) : 0;
  if (s < 5 || s > 600)
    return 0;
  return found && s < LW_FIND_S ? LW_FIND_S : s;
}
/* the countdown's number now, 0 while there is none to show */
static inline int lw_say(double left, double stall) {
  double from = stall / 2 < LW_SAY_S ? stall / 2 : LW_SAY_S;
  return left > 0 && left <= from ? (int)left + (left > (int)left) : 0;
}
#endif

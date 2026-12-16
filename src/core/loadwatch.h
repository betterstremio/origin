/* Whether the TV's player is ever going to show the picture of a stream it was asked to load (webOS: a link it never
   opens leaves the loading ring turning for ever, with no error to act on). Pure arithmetic with no clock of its own:
   the player passes the time and what it sees every frame.

   The wait is over when there is no picture and, for LW_STALL_S seconds, nothing more has been buffered; a start that
   keeps filling is left alone, up to LW_MAX_S seconds. Each new load starts the wait afresh, and so does a moment
   that excuses it (a pause, a conversion running, the player not started). */
#ifndef SB_LOADWATCH_H
#define SB_LOADWATCH_H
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
   has buffered; excused: something else explains the wait. Returns 1 when the wait is over (and keeps returning 1) */
static inline int lw_tick(LoadWatch *w, double now, unsigned gen, double buffered, int excused) {
  if (excused) {
    lw_reset(w);
    return 0;
  }
  if (!w->t0 || gen != w->gen) {
    w->t0 = w->bufAt = now;
    w->buf = buffered;
    w->gen = gen;
    return 0;
  }
  if (buffered > w->buf + LW_PROGRESS_S) {
    w->buf = buffered;
    w->bufAt = now;
  }
  return now - w->bufAt >= LW_STALL_S || now - w->t0 >= LW_MAX_S;
}
#endif

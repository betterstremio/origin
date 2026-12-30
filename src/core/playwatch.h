/* Whether a film goes on when Play is pressed after a long pause, or after the app was away (Home, the TV's own
   screensaver). The TV may have taken its decoder meanwhile, or the server its connection: the player then says
   "playing" over a black screen for ever, with no error to act on. Pure arithmetic with no clock of its own: the player
   passes the time and what it sees every frame.

   Only such a Play is watched, until the film has moved PW_MOVED_S and shown a new picture. It is loaded again at the
   same place when the clock stands still for PW_STILL_S while the player says it plays, or when a wait (buffering, a
   seek, the load itself) brings nothing more for PW_WAIT_S: a slow source that keeps filling is left alone, up to
   PW_MAX_S. After PW_TRIES loads in vain it is given up. An error of the player while the film is paused is no failure
   of the film: it is loaded again at the next Play. So is one whose decoder the system took for another app while it
   played: loaded again at once, it would only be taken again. An error that answers such a Play loads it at once. */
#ifndef SB_PLAYWATCH_H
#define SB_PLAYWATCH_H
#include <string.h>

#define PW_PAUSE_S 30.0 /* a shorter pause in front of the app costs nothing: not watched */
#define PW_STILL_S 12.0 /* (some TVs tell the time only every few seconds) */
#define PW_WAIT_S 40.0
#define PW_MAX_S 90.0
#define PW_MOVED_S 1.2 /* (a player that runs its clock on between two reports does so for a second at most) */
#define PW_PROGRESS_S 0.5 /* more buffered than this counts as progress */
#define PW_JUMP_S 3.0 /* the clock moved by more than this at once: a seek or a load, not the film playing */
#define PW_TRIES 2
#define PW_MAX_STEP_S 1.0 /* a longer gap between two calls is the app being busy, not the film */

typedef enum { PW_OK, PW_AGAIN, PW_GIVE_UP, PW_ASLEEP } PwWhat;
typedef struct {
  int paused; /* the last call saw it paused */
  int due; /* the next Play is watched */
  int on; /* one is being watched */
  int tries; /* loads made since the film last ran */
  double pausedAt, last;
  double low, at; /* where it stood when the watch began (or a jump landed), and at the last call */
  double still, wait, all; /* seconds: playing with a still clock, waiting with nothing new, waiting in all */
  double buf; /* how far it had buffered when that last grew */
  long pic; /* the pictures shown until the watch began */
} PlayWatch;

typedef struct {
  int off; /* nothing to watch: a live channel, a trailer, a party, a film that ended or failed */
  int hold; /* its stream is being found: neither time nor place counts */
  int failed; /* the player gave an error for a film that had played */
  int taken; /* and that error is the system taking its decoder for another app */
  int paused, waiting; /* waiting: buffering, loading or on its way to a place */
  double place, buffered;
  long pictures; /* new pictures shown so far, -1 unknown */
} PwSeen;

static inline void pw_reset(PlayWatch *w) {
  memset(w, 0, sizeof *w);
}
/* the app is in front again with a film that was paused, or held as the app left */
static inline void pw_back(PlayWatch *w) {
  w->paused = w->due = 1;
  w->on = 0;
}
/* Play on a film whose player was lost: it is being loaded again, and that load is watched */
static inline void pw_wake(PlayWatch *w) {
  pw_back(w);
}
static inline void pw_begin(PlayWatch *w, const PwSeen *s) {
  w->on = 1;
  w->low = w->at = s->place;
  w->still = w->wait = w->all = 0;
  w->buf = s->buffered;
  w->pic = s->pictures;
}
/* One call per frame. PW_AGAIN: load it again at its place (the load is watched on, no call is needed); PW_GIVE_UP: it
   was, and nothing came; PW_ASLEEP: the player lost the film, a paused one now (pw_wake once Play is pressed). An error
   that is not this watch's gives PW_OK */
static inline PwWhat pw_tick(PlayWatch *w, double now, const PwSeen *s) {
  double dt = w->last > 0 ? now - w->last : 0;
  w->last = now;
  dt = dt < 0 ? 0 : dt > PW_MAX_STEP_S ? PW_MAX_STEP_S : dt;
  if (s->off) {
    pw_reset(w);
    w->last = now;
    return PW_OK;
  }
  if (s->hold)
    return PW_OK;
  if (s->failed) {
    if (w->paused || s->taken) {
      pw_back(w);
      return PW_ASLEEP;
    }
    if (!w->on || w->tries >= PW_TRIES)
      return PW_OK;
    w->tries++;
    pw_begin(w, s);
    return PW_AGAIN;
  }
  if (s->paused) {
    if (!w->paused)
      w->pausedAt = now;
    if (w->on || (w->pausedAt > 0 && now - w->pausedAt >= PW_PAUSE_S))
      w->due = 1; /* (paused again before the film ran: the next Play is watched as this one was) */
    w->paused = 1;
    w->on = 0;
    return PW_OK;
  }
  if (w->paused) {
    w->paused = 0;
    w->pausedAt = 0;
    if (w->due)
      pw_begin(w, s);
    w->due = 0;
  }
  if (!w->on)
    return PW_OK;
  if (s->place < w->low || s->place - w->at > PW_JUMP_S || s->place - w->at < -PW_JUMP_S)
    w->low = s->place;
  w->at = s->place;
  if (!s->waiting && s->place >= w->low + PW_MOVED_S && (s->pictures < 0 || s->pictures != w->pic)) {
    w->on = w->tries = 0;
    return PW_OK;
  }
  if (s->waiting) {
    w->wait += dt;
    w->all += dt;
    if (s->buffered > w->buf + PW_PROGRESS_S || s->buffered < w->buf - PW_JUMP_S) { /* (less: another place, or load) */
      w->wait = 0;
      w->buf = s->buffered;
    }
  } else
    w->still += dt;
  if (w->still < PW_STILL_S && w->wait < PW_WAIT_S && w->all < PW_MAX_S)
    return PW_OK;
  if (w->tries >= PW_TRIES) {
    pw_reset(w);
    w->last = now;
    return PW_GIVE_UP;
  }
  w->tries++;
  pw_begin(w, s);
  return PW_AGAIN;
}
#endif

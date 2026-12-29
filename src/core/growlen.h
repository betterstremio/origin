#ifndef SB_GROWLEN_H
#define SB_GROWLEN_H
/* A film that is converted while it is sent, or a transport stream without a size: nobody says how long it is, and the
 * player's "length" is only as far as it has read. It grows while the film plays, so the place is always close to its
 * end: that is no reason to count the film as watched or to offer the next episode. */
#define GROWLEN_STEP 2 /* s: a length that is known does not move by this much */
#define GROWLEN_LOOK 15 /* s of play that show whether a short one grows */
#define GROWLEN_LEAST 60 /* s: one under this is not believed so soon (a slow converter adds a piece now and then) */
#define GROWLEN_REST 120 /* s of play without a change: read to its end, or a player that corrected itself */
#define GROWLEN_SURE 600 /* s: one of this much at the start is taken as it is until it grows */
typedef struct {
  double first, last, play, rest;
  int grows;
} GrowLen;
static inline void growlen_tick(GrowLen *g, double len, double dt) {
  if (!(len > 0))
    return;
  if (!(g->first > 0))
    g->first = len;
  g->play += dt;
  g->rest = len - g->last > 0.5 ? 0 : g->rest + dt;
  if (g->rest == 0)
    g->last = len;
  if (g->rest >= GROWLEN_REST) {
    g->first = len;
    g->grows = 0;
  } else if (len - g->first > GROWLEN_STEP)
    g->grows = 1;
}
/* 1: the length is the film's, 0: not known yet, -1: only as far as it has been read */
static inline int growlen_known(const GrowLen *g) {
  return g->grows ? -1 : g->first >= GROWLEN_SURE || (g->first >= GROWLEN_LEAST && g->play >= GROWLEN_LOOK);
}
/* the length to keep beside a place in such a film: the title's own when it is known, else one that leaves the place in
   the middle of the film (runtime in minutes, 0: not known) */
static inline double growlen_guess(double at, double runtime) {
  return runtime * 60 > at ? runtime * 60 : at * 1.25;
}
#endif

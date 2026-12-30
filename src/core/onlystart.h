/* A film from a server that cannot send a part of a file (no byte ranges): the player reads it from its beginning to
   its end and nothing else. A place asked at the start is not reached, and after a short break in the connection the
   server sends the file from its first byte again, so the film falls back to its beginning by itself. This says when
   that happened, and when the film is over: mpv does not say so when its sound was changed on the way. For the players
   built on mpv (video_apple.c, video_win.c), and tests/onlystart. */
#ifndef SB_ONLYSTART_H
#define SB_ONLYSTART_H
#define ONS_BACK_SEC 3 /* timestamps wander a little; a fall is more */
#define ONS_START_SEC 15 /* the first time seen after the fall; a clock that goes back to the middle is another fault \
                          */
#define ONS_END_MS 3000 /* all is read, and the clock stands this long at the end */
#define ONS_END_SEC 3
#define ONS_SEEK_MS 1500 /* the clock may still jump this long after a seek is done */
typedef struct {
  int only; /* the stream can only be read from its beginning */
  int moved; /* a seek was made */
  unsigned movedAt;
  double t, fell;
  unsigned stillAt;
  double stillT;
  int over;
} OnlyStart;
/* a seek is on its way (asked by the viewer or by the app); call while it is */
static inline void ons_seek(OnlyStart *o, unsigned ms) {
  o->moved = 1;
  o->movedAt = ms;
  o->stillAt = 0;
  o->over = 0;
}
/* the player's clock */
static inline void ons_time(OnlyStart *o, double t, unsigned ms) {
  int after = o->moved && ms - o->movedAt < ONS_SEEK_MS;
  if (o->only && !after && t < ONS_START_SEC && t < o->t - ONS_BACK_SEC)
    o->fell = o->t;
  o->t = t;
}
/* the place the film was at when it fell back, told once; 0 when it did not */
static inline double ons_fell(OnlyStart *o) {
  double at = o->fell;
  o->fell = 0;
  return at;
}
/* once a frame. runs: loaded, not paused, no seek on its way; readTo: the last second read, all: the server sent its
   last byte. 1: the film is over */
static inline int ons_over(OnlyStart *o, int runs, int all, double readTo, unsigned ms) {
  if (o->over)
    return 1;
  if (!o->only || !runs || !all || o->t <= 0 || o->t < readTo - ONS_END_SEC || o->t != o->stillT || !o->stillAt) {
    o->stillAt = o->only && runs && all ? (ms ? ms : 1) : 0;
    o->stillT = o->t;
    return 0;
  }
  return o->over = ms - o->stillAt >= ONS_END_MS;
}
#endif

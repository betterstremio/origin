/* Two rules of the converted stream (the file sent again from here as local HLS: a Dolby Vision picture rewritten, or
   a sound this TV can't decode). Pure decisions with nothing of the player's in them. */
#ifndef SB_DVSTREAM_H
#define SB_DVSTREAM_H
#include <string.h>

/* How a track's sound goes into a stream made for its picture. DTS and TrueHD never go in as they are: a TV that plays
   DTS from the file itself finds no sound at all in HLS that carries it (webOS counts 0 audio tracks), and the film
   runs silent. kind: 1 DTS, 2 TrueHD, 0 anything else; copyable: a format the stream can carry; allowed: Settings >
   Audio lets this one be converted. DVS_NO: the file plays as it is, with the TV's own HDR10 */
enum { DVS_NO, DVS_COPY, DVS_CONVERT };
static inline int dvs_sound(int kind, int copyable, int allowed) {
  if (kind)
    return allowed ? DVS_CONVERT : DVS_NO;
  return copyable ? DVS_COPY : DVS_NO;
}

/* Whether a converted profile 7 picture that didn't play says something about the TV, to be remembered for days, or
   only about this film (a source that broke off, a slow link, a sound refused). It does when the TV refused the
   picture's format before showing any; and, on a TV that gives no reason, when two films in a row showed none. A TV
   that has shown one as Dolby Vision once is not doubted again. */
typedef struct {
  char id[96]; /* the last film that showed no picture ("" none): the player keeps it over a restart */
} DvsFails;
static inline void dvs_played(DvsFails *f) {
  f->id[0] = 0;
}
static inline int dvs_refused(DvsFails *f, const char *id, int played, int refused, int shownBefore) {
  if (played || shownBefore) {
    f->id[0] = 0;
    return 0;
  }
  if (refused)
    return 1;
  char now[sizeof f->id];
  size_t n = strlen(id);
  if (n >= sizeof now)
    n = sizeof now - 1;
  memcpy(now, id, n);
  now[n] = 0;
  if (f->id[0] && strcmp(f->id, now))
    return 1;
  memcpy(f->id, now, n + 1);
  return 0;
}
#endif

/* The episode a Continue Watching card will play, read from its video id: "tt1234567:3:16" is season 3, episode 16, and
   "kitsu:42:17" is episode 17 of an anime (the number before it is the title's, its season is 1). Header only: the
   cards' code (ui/widgets.c) and its test (tests/eptag) share it. */
#ifndef SB_EPTAG_H
#define SB_EPTAG_H
#include "core/epid.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* 1 with the season and episode, 0 when the card has no episode: a film, a series whose video id is its own id, a
   video id without an episode number. up: an "Up next" card, which carries its numbers (upEp 0 or more) */
static inline int ep_parse(const char *videoId, int up, int upSe, int upEp, int *se, int *ep) {
  const char *c = strrchr(videoId, ':');
  *se = *ep = 0;
  if (up && upEp >= 0) {
    *ep = upEp;
    *se = upSe;
    return 1;
  }
  if (!c || c[1] < '0' || c[1] > '9')
    return 0;
  long s, e;
  if (epid_read(videoId, &s, &e) == EPID_ANIME) {
    *se = (int)s;
    *ep = (int)e;
    return 1;
  }
  *ep = atoi(c + 1);
  const char *p = c - 1;
  while (p > videoId && *p != ':')
    p--;
  if (*p == ':')
    *se = atoi(p + 1);
  return 1;
}

/* the badge's words: "S3 E16", or "E17" for what is numbered without seasons, as anime; empty when there is no episode
   to name. id is the title's own id: a video id equal to it is the whole title (a film, or a series with no episode
   known) */
static inline int ep_tag(const char *type, const char *id, const char *videoId, int up, int upSe, int upEp, int anime,
                         char *out, size_t cap) {
  int se, ep;
  out[0] = 0;
  if (!strcmp(type, "movie") || !strcmp(videoId, id) || !ep_parse(videoId, up, upSe, upEp, &se, &ep) || ep < 0)
    return 0;
  if (anime || se < 0) /* (or "Up next" from a list without seasons) */
    snprintf(out, cap, "E%d", ep);
  else
    snprintf(out, cap, "S%d E%d", se, ep);
  return out[0] != 0;
}
#endif

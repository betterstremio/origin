/* The season and episode in a video's id, for when its metadata is not at hand: read from it, or put in it. */
#ifndef SB_EPID_H
#define SB_EPID_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
enum { EPID_NONE, EPID_SEASON, EPID_ANIME };
/* the length of the prefix of an anime title's id ("kitsu:7442"), 0 for any other id */
static inline size_t epid_anime(const char *id) {
  static const char *const ANIME[] = { "kitsu:", "mal:", "anilist:", "anidb:" };
  for (size_t i = 0; i < sizeof ANIME / sizeof *ANIME; i++)
    if (!strncmp(id, ANIME[i], strlen(ANIME[i])))
      return strlen(ANIME[i]);
  return 0;
}
/* "tt123:2:5" -> 2, 5 (EPID_SEASON). An anime id has no season, its number is the title's: "kitsu:7442:5" -> 1, 5
   (EPID_ANIME: season 1, as the anime addons number their episodes). Anything else: EPID_NONE, nothing written */
static inline int epid_read(const char *vid, long *season, long *episode) {
  const char *b = vid ? strrchr(vid, ':') : NULL, *a = b;
  while (a && a > vid && a[-1] != ':')
    a--;
  if (!b || a == vid || a == b)
    return EPID_NONE;
  char *e1, *e2;
  long s = strtol(a, &e1, 10), e = strtol(b + 1, &e2, 10);
  if (e1 != b || e2 == b + 1 || *e2)
    return EPID_NONE;
  size_t pre = epid_anime(vid);
  int anime = pre && a == vid + pre;
  *season = anime ? 1 : s;
  *episode = e;
  return anime ? EPID_ANIME : EPID_SEASON;
}
/* The video's id of an episode told as numbers, as epid_read takes it apart; season 0 is the specials, an anime title's
   id takes none. With no episode, or a season that is not known (below 0) where one is needed: the title's own id */
static inline void epid_write(char *out, size_t cap, const char *id, int season, int episode) {
  if (episode > 0 && epid_anime(id))
    snprintf(out, cap, "%s:%d", id, episode);
  else if (episode > 0 && season >= 0)
    snprintf(out, cap, "%s:%d:%d", id, season, episode);
  else
    snprintf(out, cap, "%s", id);
}
/* the season to look for in the names of a pack's files (core/epfile.h): an anime id's details say 1 for every title, a
   third season too, so none is known */
static inline int epid_pack_season(const char *vid, int season) {
  long s, e;
  return epid_read(vid, &s, &e) == EPID_ANIME ? -1 : season;
}
#endif

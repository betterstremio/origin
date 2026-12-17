#ifndef SB_KIDS_H
#define SB_KIDS_H
#include "core/rating.h"
#include <string.h>

/* A notice can guess an age from arbitrary text. Admission requires a
   recognised certificate from the selected region, never the US fallback. */
static inline int kids_allowed(const Rating *r, int limit) {
  if (!r || !r->regional || limit < 0 || limit > 17)
    return 0;
  static const struct { const char *code; int age; } certs[] = {
    {"G", 0}, {"TV-Y", 0}, {"TV-G", 0}, {"L", 0}, {"AL", 0}, {"TP", 0},
    {"PG", 7}, {"TV-PG", 7}, {"TV-Y7", 7}, {"TV-Y7-FV", 7},
    {"PG-13", 13}, {"TV-14", 14}, {"12A", 12}
  };
  for (size_t i = 0; i < sizeof certs / sizeof *certs; ++i)
    if (!strcmp(r->rating, certs[i].code))
      return certs[i].age <= limit;
  size_t n = strspn(r->rating, "0123456789");
  if (!n || n > 2 || (n == 2 && r->rating[0] == '0') ||
      (r->rating[n] && strcmp(r->rating + n, "+")))
    return 0;
  int age = r->rating[0] - '0';
  if (n == 2)
    age = age * 10 + r->rating[1] - '0';
  return age <= limit;
}

static inline int kids_video_allowed(const char *kind, const char *selected, const Rating *certificate,
                                     int limit, int live, const char *type, const char *id, const char *vid) {
  if (!type || !id || !vid || !*id || strcmp(selected, id) || strcmp(kind, type))
    return 0;
  if (live && !strcmp(kind, "tv"))
    return !strcmp(id, vid);
  if (!kids_allowed(certificate, limit))
    return 0;
  if (!strcmp(type, "movie"))
    return !strcmp(id, vid);
  size_t n = strlen(id);
  if (strcmp(type, "series") || strncmp(id, vid, n) || vid[n] != ':')
    return 0;
  const char *season = vid + n + 1;
  size_t m = strspn(season, "0123456789");
  if (!m || season[m] != ':' || !season[m + 1])
    return 0;
  const char *ep = season + m + 1;
  return !ep[strspn(ep, "0123456789")];
}
#endif

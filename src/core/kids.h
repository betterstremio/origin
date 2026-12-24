#ifndef SB_KIDS_H
#define SB_KIDS_H
#include "core/rating.h"
#include <string.h>

/* A notice can guess an age from arbitrary text. Admission needs the certificate that rating.c matched for the title's
   country and kind (certified), never a fallback country, a Wikidata answer or a code the country does not use. */
static inline int kids_allowed(const Rating *r, int limit) {
  return r && r->certified && limit >= 0 && limit <= 17 && r->certifiedAge <= limit;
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

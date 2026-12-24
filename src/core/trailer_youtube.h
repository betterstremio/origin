/* What counts as a YouTube video id: shared by the trailer resolver (trailer.c) and the choice of TMDB's videos
   (trailerloc.c), so the one never picks an id the other rejects. */
#ifndef SB_TRAILER_YOUTUBE_H
#define SB_TRAILER_YOUTUBE_H
#include <string.h>

static inline int valid_yt(const char *s) {
  size_t n = strlen(s);
  if (n < 6 || n > 16)
    return 0;
  for (size_t i = 0; i < n; i++) {
    char c = s[i];
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-'))
      return 0;
  }
  return 1;
}
#endif

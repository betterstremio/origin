/* An episode's still in place of TheTVDB's old one. TVDB's pictures from before its v4 API are 400x225, the card shows
   them blurred; TMDB's still of the same episode, through metahub (as the detail page already asks for an episode with
   no picture), is 780 wide. The IMDb id is the episode's own ("tt123:2:5"), else the title's with the episode's
   numbers in it: imdbSeason / imdbEpisode when the addon gives them, else its season and episode. An anime opened by a
   kitsu: / mal: / anilist: / anidb: id is one season of the IMDb series, its episodes say season 1, so there the
   numbers must be the imdb ones: without them the addon's picture stays (a blurred still is better than another
   episode's). Header only: the detail page (screens/detail.c) and its test (tests/epstill) share it. */
#ifndef SB_EPSTILL_H
#define SB_EPSTILL_H
#include <stdio.h>
#include <string.h>

/* 1 when out holds TMDB's still for this episode and thumb is one of TVDB's old pictures; 0 leaves out as it was.
   imdbSe / imdbEp: the video's imdbSeason / imdbEpisode, -1 when it has none */
static inline int ep_still_for_tvdb(const char *thumb, const char *vid, const char *imdb, int season, int episode,
                                    int imdbSe, int imdbEp, const char *size, char *out, size_t cap) {
  if (!thumb || !strstr(thumb, "artworks.thetvdb.com/banners/") || strstr(thumb, "/v4/") || !strstr(thumb, "episodes/"))
    return 0;
  char tt[32] = "";
  int se = -1, ep = -1;
  if (vid && !strncmp(vid, "tt", 2) && sscanf(vid, "%31[^:]:%d:%d", tt, &se, &ep) == 3) {
  } else if (imdb && !strncmp(imdb, "tt", 2) && strlen(imdb) < sizeof tt) {
    snprintf(tt, sizeof tt, "%s", imdb);
    if (imdbSe >= 0 && imdbEp > 0) {
      se = imdbSe;
      ep = imdbEp;
    } else if (vid && (!strncmp(vid, "kitsu:", 6) || !strncmp(vid, "mal:", 4) || !strncmp(vid, "anilist:", 8) ||
                       !strncmp(vid, "anidb:", 6)))
      return 0;
    else {
      se = season;
      ep = episode;
    }
  } else
    tt[0] = 0;
  if (!tt[0] || se < 0 || ep <= 0)
    return 0;
  snprintf(out, cap, "https://episodes.metahub.space/%s/%d/%d/%s.jpg", tt, se, ep, size);
  return 1;
}
#endif

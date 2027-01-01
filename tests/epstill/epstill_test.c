/* an episode's still in place of TheTVDB's old picture (core/epstill.h): which pictures are swapped, and for what */
#include "core/epstill.h"
#include <stdio.h>
#include <string.h>

static int failed;
static void still2(const char *what, const char *thumb, const char *vid, const char *imdb, int se, int ep, int ise,
                   int iep, const char *want) {
  char out[256] = "";
  int got = ep_still_for_tvdb(thumb, vid, imdb, se, ep, ise, iep, "w780", out, sizeof out);
  int ok = want ? got && !strcmp(out, want) : !got && !out[0];
  printf("%s %s: \"%s\"\n", ok ? "ok  " : "FAIL", what, out);
  if (!ok)
    failed++;
}
static void still(const char *what, const char *thumb, const char *vid, const char *imdb, int se, int ep,
                  const char *want) {
  still2(what, thumb, vid, imdb, se, ep, -1, -1, want);
}

#define OLD "https://artworks.thetvdb.com/banners/episodes/81189/349232.jpg"
int main(void) {
  still("old TVDB picture, IMDb episode id", OLD, "tt0903747:2:5", NULL, 2, 5,
        "https://episodes.metahub.space/tt0903747/2/5/w780.jpg");
  still("the id's numbers win over the meta's", OLD, "tt0903747:2:5", "tt0903747", 9, 9,
        "https://episodes.metahub.space/tt0903747/2/5/w780.jpg");
  still2("anime id: imdbSeason / imdbEpisode", OLD, "kitsu:13569:1", "tt2560140", 1, 1, 3, 1,
         "https://episodes.metahub.space/tt2560140/3/1/w780.jpg");
  still("anime id without them: a season of its own, the addon's picture stays", OLD, "kitsu:13569:1", "tt2560140", 1,
        1, NULL);
  still("mal: id without them", OLD, "mal:16498:1", "tt2560140", 1, 1, NULL);
  still("anilist: id without them", OLD, "anilist:16498:1", "tt2560140", 1, 1, NULL);
  still("anidb: id without them", OLD, "anidb:9541:1", "tt2560140", 1, 1, NULL);
  still("other ids: the title's imdb_id with the season and episode", OLD, "tmdb:1429:3:4", "tt2560140", 3, 4,
        "https://episodes.metahub.space/tt2560140/3/4/w780.jpg");
  still2("imdbSeason / imdbEpisode win over season and episode", OLD, "tmdb:1429:3:4", "tt2560140", 3, 4, 2, 9,
         "https://episodes.metahub.space/tt2560140/2/9/w780.jpg");
  still("specials are season 0", OLD, "tt0903747:0:1", NULL, 0, 1,
        "https://episodes.metahub.space/tt0903747/0/1/w780.jpg");
  still("TVDB v4 pictures are big already", "https://artworks.thetvdb.com/banners/v4/episode/349232/screencap/1.jpg",
        "tt0903747:2:5", NULL, 2, 5, NULL);
  still("a TVDB poster, not an episode", "https://artworks.thetvdb.com/banners/posters/81189-1.jpg", "tt0903747:2:5",
        NULL, 2, 5, NULL);
  still("another host", "https://image.tmdb.org/t/p/w300/abc.jpg", "tt0903747:2:5", NULL, 2, 5, NULL);
  still("no picture", NULL, "tt0903747:2:5", NULL, 2, 5, NULL);
  still2("no IMDb id anywhere", OLD, "kitsu:1376:3", NULL, 1, 3, 1, 3, NULL);
  still("no episode number", OLD, "tmdb:1429:3:0", "tt2560140", 3, 0, NULL);
  still("no season", OLD, "tmdb:1429:0:3", "tt2560140", -1, 3, NULL);
  if (failed)
    printf("%d failed\n", failed);
  return failed != 0;
}

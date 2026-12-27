/* a video's id and the season and episode in it (core/epid.h), read and put together: a phone casting an episode names
   it by its numbers, and what is saved here must be the id the title's own list has */
#include "core/epid.h"

static int failed;
static void made(const char *what, const char *id, int season, int episode, const char *want) {
  char out[96];
  epid_write(out, sizeof out, id, season, episode);
  int ok = !strcmp(out, want);
  long s = -1, e = -1;
  if (ok && strcmp(want, id)) /* (and read back as the same episode) */
    ok = epid_read(out, &s, &e) && e == episode && s == (epid_anime(id) ? 1 : season);
  printf("%s %s: \"%s\"\n", ok ? "ok  " : "FAIL", what, out);
  failed += !ok;
}
static void taken(const char *what, const char *vid, int kind, long season, long episode) {
  long s = 0, e = 0;
  int ok = epid_read(vid, &s, &e) == kind && s == season && e == episode;
  printf("%s %s: %s\n", ok ? "ok  " : "FAIL", what, vid);
  failed += !ok;
}

int main(void) {
  made("an episode", "tt0944947", 3, 9, "tt0944947:3:9");
  made("a special", "tt0944947", 0, 2, "tt0944947:0:2");
  made("anime sent with a season", "kitsu:7442", 1, 5, "kitsu:7442:5");
  made("anime of a later season", "mal:16498", 2, 5, "mal:16498:5");
  made("anime with none", "anilist:21", -1, 5, "anilist:21:5");
  made("anime, season 0", "anidb:69", 0, 5, "anidb:69:5");
  made("another catalogue's id", "tmdb:1399", 1, 2, "tmdb:1399:1:2");
  made("a film", "tt0111161", -1, 0, "tt0111161");
  made("a season and no episode", "tt0944947", 2, 0, "tt0944947");
  made("an episode and no season", "tt0944947", -1, 4, "tt0944947");
  taken("an episode", "tt0944947:3:9", EPID_SEASON, 3, 9);
  taken("a special", "tt0944947:0:2", EPID_SEASON, 0, 2);
  taken("anime", "kitsu:7442:5", EPID_ANIME, 1, 5);
  taken("another catalogue's", "tmdb:1399:1:2", EPID_SEASON, 1, 2);
  taken("a title", "kitsu:7442", EPID_NONE, 0, 0);
  taken("a film", "tt0111161", EPID_NONE, 0, 0);
  if (failed)
    printf("%d FAILED\n", failed);
  return failed != 0;
}

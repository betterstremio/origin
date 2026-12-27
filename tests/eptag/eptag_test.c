/* the episode badge of a Continue Watching card (core/eptag.h): the numbers it names, and the cards that get none */
#include "core/eptag.h"
#include <stdio.h>
#include <string.h>

static int failed;
static void tag(const char *what, const char *type, const char *id, const char *vid, int up, int upSe, int upEp,
                int anime, const char *want) {
  char out[24];
  int got = ep_tag(type, id, vid, up, upSe, upEp, anime, out, sizeof out);
  int ok = want ? got && !strcmp(out, want) : !got && !out[0];
  printf("%s %s: \"%s\"\n", ok ? "ok  " : "FAIL", what, out);
  if (!ok)
    failed++;
}

int main(void) {
  tag("series resumed", "series", "tt0001", "tt0001:3:16", 0, 0, 0, 0, "S3 E16");
  tag("two-digit season", "series", "tt0002", "tt0002:12:104", 0, 0, 0, 0, "S12 E104");
  tag("specials are season 0", "series", "tt0003", "tt0003:0:2", 0, 0, 0, 0, "S0 E2");
  tag("up next: its own numbers", "series", "tt0001", "tt0001:3:17", 1, 3, 17, 0, "S3 E17");
  tag("up next across a season", "series", "tt0001", "tt0001:4:1", 1, 4, 1, 0, "S4 E1");
  tag("up next in a list without seasons", "series", "ab:1", "ab:1:p4", 1, -1, 4, 0, "E4");
  tag("up next without numbers: from the id", "series", "tt0001", "tt0001:4:1", 1, 0, -1, 0, "S4 E1");
  tag("an episode 0", "series", "tt0008", "tt0008:3:0", 0, 0, 0, 0, "S3 E0");
  tag("an episode 0 up next", "series", "tt0008", "tt0008:3:0", 1, 3, 0, 0, "S3 E0");
  tag("an episode 0 of an anime", "series", "kitsu:856", "kitsu:856:0", 1, 1, 0, 1, "E0");
  tag("an anime not known as one", "series", "kitsu:856", "kitsu:856:4", 0, 0, 0, 0, "S1 E4");
  tag("a video id with no number", "series", "ab:1", "ab:1:p4", 0, 0, 0, 0, NULL);
  tag("anime: no season", "series", "kitsu:99", "kitsu:99:17", 0, 0, 0, 1, "E17");
  tag("anime up next", "series", "kitsu:99", "kitsu:99:18", 1, 1, 18, 1, "E18");
  tag("a film", "movie", "tt0004", "tt0004", 0, 0, 0, 0, NULL);
  tag("a film with an episode-like id", "movie", "tt0004", "tt0004:1:2", 0, 0, 0, 0, NULL);
  tag("a series whose video id is its id", "series", "tt0005", "tt0005", 0, 0, 0, 0, NULL);
  tag("an anime whose video id is its id", "series", "kitsu:5", "kitsu:5", 0, 0, 0, 1, NULL);
  tag("no episode number", "series", "tt0006", "tt0006:2:", 0, 0, 0, 0, NULL);
  tag("empty video id", "series", "tt0007", "", 0, 0, 0, 0, NULL);
  if (failed)
    printf("%d failed\n", failed);
  return failed != 0;
}

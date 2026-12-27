/* core/keepnext.c: which of a show's episodes to queue and which to remove, on made-up shows. */
#include "core/keepnext.h"
#include "core/upnext.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(c, what)                               \
  do {                                               \
    if (!(c)) {                                      \
      fails++;                                       \
      printf("FAIL %s (line %d)\n", what, __LINE__); \
    }                                                \
  } while (0)

enum { NOW = 1700000000 };
/* two specials, S1 E1 to E4, S2 E1 to E4 of which E3 has no date and E4 is out next century */
static cJSON *show(void) {
  cJSON *l = cJSON_CreateArray();
  for (int s = 0; s <= 2; s++)
    for (int e = 1; e <= (s ? 4 : 2); e++) {
      cJSON *v = cJSON_CreateObject();
      char id[32];
      snprintf(id, sizeof id, "tt1:%d:%d", s, e);
      cJSON_AddStringToObject(v, "id", id);
      cJSON_AddNumberToObject(v, "season", s);
      cJSON_AddNumberToObject(v, "episode", e);
      if (s != 2 || e != 3)
        cJSON_AddStringToObject(v, "released", s == 2 && e == 4 ? "2999-01-01T00:00:00Z" : "2020-01-01T00:00:00Z");
      cJSON_AddItemToArray(l, v);
    }
  return l;
}
/* the library's item: at episode cur, to % of it, with the episodes of "seen" ("1:1 1:2") marked */
static cJSON *item(const char *cur, int to, const char *seen) {
  cJSON *l = cJSON_CreateObject(), *s = cJSON_AddObjectToObject(l, "state");
  char id[32], list[256];
  snprintf(id, sizeof id, "tt1:%s", cur);
  cJSON_AddStringToObject(s, "video_id", *cur ? id : "");
  cJSON_AddNumberToObject(s, "timeOffset", to * 10000);
  cJSON_AddNumberToObject(s, "duration", 1000000);
  cJSON *w = cJSON_AddArrayToObject(s, "watchedEpisodes");
  snprintf(list, sizeof list, "%s", seen);
  for (char *t = strtok(list, " "); t; t = strtok(NULL, " ")) {
    snprintf(id, sizeof id, "tt1:%s", t);
    cJSON_AddItemToArray(w, cJSON_CreateString(id));
  }
  return l;
}
/* files: "1:3h 1:4a": h by hand, a automatic (both here), q automatic and not here yet, p the same paused, r here and
   part of the way through. The answer: "+1:4 -1:2" */
static const char *plan(cJSON *lit, KeepRule r, const char *files) {
  static char out[256];
  static cJSON *videos;
  static char vid[16][32];
  KeepFile f[16] = { 0 };
  int n = 0, drop[16];
  char list[256];
  if (!videos)
    videos = show();
  snprintf(list, sizeof list, "%s", files);
  for (char *t = strtok(list, " "); t; t = strtok(NULL, " "), n++) {
    char k = t[strlen(t) - 1];
    sscanf(t, "%d:%d", &f[n].season, &f[n].episode);
    snprintf(vid[n], sizeof vid[n], "tt1:%d:%d", f[n].season, f[n].episode);
    f[n].vid = vid[n];
    f[n].automatic = k != 'h';
    f[n].ready = k == 'h' || k == 'a' || k == 'r';
    f[n].paused = k == 'p';
    f[n].position = k == 'r' ? 300 : 0;
  }
  if (!r.now)
    r.now = NOW;
  const cJSON *add[KEEP_MAX];
  int nadd = keep_plan(lit, videos, &r, f, n, add, drop), len = 0;
  out[0] = 0;
  for (int i = 0; i < nadd; i++)
    len += snprintf(out + len, sizeof out - len, "%s+%s", len ? " " : "",
                    cJSON_GetObjectItem(add[i], "id")->valuestring + 4);
  for (int i = 0; i < n; i++)
    if (drop[i])
      len += snprintf(out + len, sizeof out - len, "%s-%d:%d", len ? " " : "", f[i].season, f[i].episode);
  cJSON_Delete(lit);
  return out;
}
static void is(const char *got, const char *want, const char *what) {
  if (strcmp(got, want)) {
    fails++;
    printf("FAIL %s: \"%s\", not \"%s\"\n", what, got, want);
  }
}

int main(void) {
  KeepRule three = { .keep = 3 }, one = { .keep = 1 }, del = { .keep = 1, .deleteWatched = 1 };

  /* what to queue */
  is(plan(item("1:1", 0, "1:1"), three, "1:1h"), "+1:2 +1:3 +1:4", "the next three after a finished one");
  is(plan(item("1:1", 97, ""), one, "1:1h"), "+1:2", "played to its credits is finished too");
  is(plan(item("1:2", 40, "1:1"), three, "1:1h"), "+1:2 +1:3 +1:4", "one begun is the first of them");
  is(plan(item("1:1", 0, "1:1 1:3"), three, "1:2a"), "+1:4 +2:1", "what is here and what was seen is left out");
  is(plan(item("1:4", 0, "1:4"), three, ""), "+2:1 +2:2",
     "the next season goes on; no date, or not aired: not asked for");
  is(plan(item("2:2", 0, "2:2"), three, ""), "", "nothing is out yet");
  KeepRule later = { .keep = 3, .now = (time_t)32503680000 }; /* the year 3000 */
  is(plan(item("2:2", 0, "2:2"), later, ""), "+2:3 +2:4", "one without a date is out once a later one is");
  is(plan(item("0:1", 0, "0:1"), three, "1:2h"), "+1:3 +1:4", "a special is no place, and none is queued");
  is(plan(item("0:1", 0, "0:1"), three, ""), "", "no place at all: nothing");
  is(plan(NULL, three, "1:3h 1:2h"), "+1:4", "never played: from the first downloaded one");
  is(plan(item("", 0, "1:2 1:3"), one, "1:3h 1:2h"), "+1:4", "all of those seen: after the last");
  is(plan(item("1:1", 0, "1:1"), one, "1:2q"), "", "one on its way counts");
  static const char refused[1][80] = { "tt1:1:2" };
  KeepRule no2 = { .keep = 2, .refused = refused, .nrefused = 1 };
  is(plan(item("1:1", 0, "1:1"), no2, ""), "+1:3", "a deleted one does not come back, nor one more for it");

  /* what to remove */
  is(plan(item("1:2", 0, "1:1 1:2"), del, "1:1h 1:2a 1:3a"), "-1:2", "a watched one, never one added by hand");
  is(plan(item("1:2", 0, "1:1 1:2"), one, "1:1h 1:2a 1:3a"), "", "none unless asked for");
  is(plan(item("1:2", 40, "1:1 1:2"), del, "1:2r 1:3a"), "", "one being watched again stays");
  is(plan(item("1:2", 97, "1:1 1:2"), del, "1:2r 1:3a"), "-1:2", "one left in its credits goes");
  is(plan(item("1:2", 90, "1:1 1:2"), del, "1:2a 1:3a"), "-1:2", "or ended by Next episode");
  is(plan(item("1:1", 0, "1:1"), one, "1:2a 1:3q 1:4p"), "-1:3",
     "fewer kept: the surplus leaves the queue, unless paused");
  is(plan(item("1:2", 0, "1:2"), one, "1:2q"), "+1:3 -1:2", "one watched before it was here is not fetched");
  is(plan(NULL, one, "1:1h 1:4q"), "", "no library item yet: nothing goes");

  /* while the player is open */
  KeepRule play = { .keep = 1, .deleteWatched = 1, .playing = 1 };
  is(plan(item("1:2", 0, "1:2"), play, "1:2a"), "+1:3", "a download playing: the next is queued, nothing goes");
  is(plan(item("1:2", 0, "1:2"), play, "1:1h"), "", "a stream playing: nothing until it is left");

  /* trying again, and the space left free */
  CHECK(!keep_try_again(1, NOW, NOW + 3599) && keep_try_again(1, NOW, NOW + 3600), "an hour after the first failure");
  CHECK(!keep_try_again(2, NOW, NOW + 3600) && keep_try_again(2, NOW, NOW + 6 * 3600), "then six");
  CHECK(!keep_try_again(3, NOW, NOW + 6 * 3600) && keep_try_again(3, NOW, NOW + 86400), "then a day");
  CHECK(!keep_try_again(4, NOW, NOW + 100 * 86400), "then no more");
  CHECK(keep_try_again(1, NOW, NOW - 5), "a clock set back does not hold it up");
  CHECK(keep_spare(16000000000) == 2000000000 && keep_spare(64000000000) == 3200000000 &&
            keep_spare(512000000000) == 8000000000,
        "a twentieth stays free, from 2 to 8 GB");
  if (!fails)
    printf("keepnext: ok\n");
  return fails != 0;
}

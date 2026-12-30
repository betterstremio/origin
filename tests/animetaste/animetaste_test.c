/* Which anime of the library say what the viewer likes (core/anime_taste.c): the ones watched last, wherever they
   stand in the library, and only those are named as watched. */
#include "../../src/core/anime_taste.c"

/* ---- stubs ---- */
static cJSON *lib;
static unsigned version;
cJSON *lib_all(void) {
  return lib;
}
unsigned lib_version(void) {
  return version;
}
int lib_id_is_anime(const char *type, const char *id) {
  (void)type;
  return !strncmp(id, "anilist:", 8);
}
int lib_seen(const cJSON *it) {
  const cJSON *st = js_obj(it, "state");
  if (js_num(st, "timesWatched", 0) > 0 || js_bool(st, "flaggedWatched", 0))
    return 1;
  return strcmp(js_str(it, "type", ""), "movie") && js_num(st, "timeOffset", 0) > 0;
}
unsigned anime_map_version(void) {
  return 1;
}
void anilist_resolve(const char *id, AlIdCb cb, void *ud) {
  cb(atoi(id + 8), ud);
}
unsigned anilist_media_info(int id, AlInfoCb cb, void *ud) {
  AlInfo in = { .id = id, .ngenres = 1 };
  snprintf(in.genres[0], sizeof in.genres[0], "G%d", id);
  cb(&in, 0, ud);
  return 1;
}
int anilist_facts(int id, AlFacts *f) {
  (void)id, (void)f;
  return 0;
}

/* ---- the test ---- */
static int fails, checks;
#define CHECK(c, what)                               \
  do {                                               \
    checks++;                                        \
    if (!(c)) {                                      \
      fails++;                                       \
      printf("FAIL %s (line %d)\n", what, __LINE__); \
    }                                                \
  } while (0)
static void library(void) {
  cJSON_Delete(lib);
  lib = cJSON_CreateObject();
  version++;
}
static void when(cJSON *o, const char *key, int daysAgo) {
  char s[40];
  time_t t = time(NULL) - daysAgo * 86400;
  strftime(s, sizeof s, "%Y-%m-%dT%H:%M:%S.000Z", gmtime(&t));
  cJSON_AddStringToObject(o, key, s);
}
/* a title touched `touched` days ago, and watched `watched` days ago up to `part` of it (-1: not watched) */
static void title(int id, const char *type, int touched, int watched, double part) {
  char k[32], n[32];
  snprintf(k, sizeof k, "anilist:%d", id);
  snprintf(n, sizeof n, "Title %d", id);
  cJSON *it = cJSON_AddObjectToObject(lib, k), *st = cJSON_AddObjectToObject(it, "state");
  cJSON_AddStringToObject(it, "_id", k);
  cJSON_AddStringToObject(it, "type", type);
  cJSON_AddStringToObject(it, "name", n);
  when(it, "_mtime", touched);
  if (watched < 0)
    return;
  when(st, "lastWatched", watched);
  cJSON_AddNumberToObject(st, "timeOffset", part * 1000);
  cJSON_AddNumberToObject(st, "duration", 1000);
}
static int ids[MAX_SEEDS];
static char names[MAX_SEEDS][96];
static int recent(void) {
  anime_taste_begin();
  return anime_taste_recent(ids, names, MAX_SEEDS);
}

int main(void) {
  /* a long library whose newest ones come last */
  library();
  for (int i = 1; i <= 60; i++)
    title(i, "series", 100 - i, 100 - i, 0.5);
  int n = recent(), inOrder = n == MAX_SEEDS;
  for (int i = 0; i < n; i++)
    inOrder &= ids[i] == 60 - i;
  CHECK(inOrder, "the last watched count, at the end of a long library too, newest first");
  CHECK(!strcmp(names[0], "Title 60"), "with their names");
  /* the same with the newest first */
  library();
  for (int i = 60; i >= 1; i--)
    title(i, "series", 100 - i, 100 - i, 0.5);
  CHECK(recent() == MAX_SEEDS && ids[0] == 60 && ids[MAX_SEEDS - 1] == 49, "and at the start of it");

  /* only on My List: it counts for the taste, and is not named as watched */
  library();
  title(1, "series", 0, -1, 0);
  title(2, "series", 30, 30, 0.5);
  CHECK(recent() == 1 && ids[0] == 2, "a title only on My List is not one that was watched");
  CHECK(anime_taste_seeds() == 2 && anime_taste_has(1), "but it counts");
  char g[2][24];
  CHECK(anime_taste_genres(g, 2) == 2 && !strcmp(g[0], "G2"), "less than the watched one");
  library();
  title(1, "series", 0, -1, 0);
  CHECK(recent() == 0 && anime_taste_seeds() == 1, "nothing watched: nothing is named");

  /* the watched ones keep their place among many that were listed later */
  library();
  title(99, "series", 90, 90, 0.5);
  for (int i = 1; i <= 30; i++)
    title(i, "series", 0, -1, 0);
  CHECK(recent() == 1 && ids[0] == 99, "a watched one is not pushed out by thirty listed since");

  /* when it was watched, not when it was last touched */
  library();
  title(1, "series", 0, 40, 0.5);
  title(2, "series", 5, 5, 0.5);
  CHECK(recent() == 2 && ids[0] == 2, "the day it was watched is what counts");

  /* a film left at its start was not watched */
  library();
  title(1, "movie", 1, 1, 0.05);
  title(2, "movie", 2, 2, 0.6);
  CHECK(recent() == 1 && ids[0] == 2, "a film left at its start is not one that was watched");

  cJSON_Delete(lib);
  printf("%d checks, %d failed\n", checks, fails);
  return fails != 0;
}

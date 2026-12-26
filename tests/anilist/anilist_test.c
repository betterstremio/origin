/* AniList's info requests (core/anilist.c) with the network stubbed: an answer without a Media ends the request with
   no info, once, and is not kept in the disk cache; a good one gives its facts and is kept. */
#include "../../src/core/anilist.c"
#include <dirent.h>

/* ---- stubs ---- */
static char dataDir[512];
const char *store_data_dir(void) {
  return dataDir;
}
const char *T(const char *en) {
  return en;
}
const char *T1(const char *en, const char *k1, const char *v1) {
  (void)k1, (void)v1;
  return en;
}
const char *T2(const char *en, const char *k1, const char *v1, const char *k2, const char *v2) {
  (void)k1, (void)v1, (void)k2, (void)v2;
  return en;
}
const char *anime_map_imdb(int alid) {
  (void)alid;
  return NULL;
}
int anime_map_known(int alid) {
  (void)alid;
  return 0;
}
int anime_map_kitsu(int alid) {
  (void)alid;
  return 0;
}
int anime_map_season(int alid) {
  (void)alid;
  return 0;
}
int anime_map_alid(const char *imdb) {
  (void)imdb;
  return 0;
}
void anime_map_want(const int *alids, int n) {
  (void)alids, (void)n;
}
void anime_map_tick(void) {}
void itemlist_free(ItemList *l) {
  free(l);
}
cJSON *net_json(const unsigned char *body) {
  return body ? cJSON_Parse((const char *)body) : NULL;
}
void net_json_free(cJSON *j) {
  cJSON_Delete(j);
}
unsigned net_get(const char *url, NetCb cb, void *ud) {
  (void)url, (void)cb, (void)ud;
  return 0;
}
unsigned net_file(const char *path, NetCb cb, void *ud) { /* the cache is read at once */
  FILE *f = fopen(path, "rb");
  if (!f)
    return 0;
  static unsigned char b[8192];
  size_t n = fread(b, 1, sizeof b - 1, f);
  fclose(f);
  b[n] = 0;
  cb(200, b, n, ud);
  return 1;
}
static NetCb sentCb;
static void *sentUd;
static int sent;
static char sentBody[4096];
unsigned net_post_hdr_t(const char *url, const char *body, const char *contentType, const char *headers, int timeoutMs,
                        NetCb cb, void *ud) {
  snprintf(sentBody, sizeof sentBody, "%s", body);
  (void)url, (void)contentType, (void)headers, (void)timeoutMs;
  sentCb = cb;
  sentUd = ud;
  sent++;
  return 1;
}
static void answer(int status, const char *body) {
  NetCb cb = sentCb;
  sentCb = NULL;
  cb(status, (const unsigned char *)body, strlen(body), sentUd);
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
static int calls, gotInfo, gotId;
static char gotGenre[32];
static void on_info(const AlInfo *in, int cached, void *ud) {
  (void)cached, (void)ud;
  calls++;
  gotInfo = in != NULL;
  gotId = in ? in->id : 0;
  snprintf(gotGenre, sizeof gotGenre, "%s", in && in->ngenres ? in->genres[0] : "");
}
static int listed;
static char firstId[64];
static void on_list(ItemList *l, int cached, void *ud) {
  (void)cached, (void)ud;
  calls++;
  listed = l->n;
  snprintf(firstId, sizeof firstId, "%s", l->n ? l->items[0].id : "");
  free(l->items);
  free(l);
}
static int cache_files(void) {
  int n = 0;
  DIR *d = opendir(dataDir);
  struct dirent *e;
  while (d && (e = readdir(d)))
    if (!strncmp(e->d_name, "al_", 3))
      n++;
  if (d)
    closedir(d);
  return n;
}
int main(int argc, char **argv) {
  snprintf(dataDir, sizeof dataDir, "%s", argc > 1 ? argv[1] : "/tmp");

  /* a 200 whose Media is null: the request ends with no info, and nothing is cached */
  anilist_media_info(21, on_info, NULL);
  CHECK(sent == 1 && sentCb, "the info request is sent");
  answer(200, "{\"data\":{\"Media\":null}}");
  CHECK(calls == 1 && !gotInfo, "no Media: the caller hears once, with no info");
  CHECK(cache_files() == 0, "and the empty answer is not kept");
  CHECK(qn == 0 && infl == 0 && !qh, "nothing waits in the queue");

  /* a Media with no id is no answer either */
  calls = 0;
  anilist_media_info(22, on_info, NULL);
  answer(200, "{\"data\":{\"Media\":{\"id\":0,\"genres\":[\"Drama\"]}}}");
  CHECK(calls == 1 && !gotInfo && cache_files() == 0, "a Media without an id: no info, nothing kept");

  /* a good answer: its facts, and kept for the next ask */
  calls = 0;
  anilist_media_info(23, on_info, NULL);
  answer(200, "{\"data\":{\"Media\":{\"id\":23,\"format\":\"TV\",\"genres\":[\"Action\"],\"tags\":[],"
              "\"studios\":{\"nodes\":[{\"name\":\"S\"}]}}}}");
  CHECK(calls == 1 && gotInfo && gotId == 23 && !strcmp(gotGenre, "Action"), "a good answer gives its facts");
  CHECK(cache_files() == 1, "and is kept");

  /* asked again: from the cache, no request */
  calls = 0;
  int before = sent;
  anilist_media_info(23, on_info, NULL);
  CHECK(calls == 1 && gotId == 23 && sent == before, "asked again: answered from the cache");

  /* the seasons: December's is autumn, and the one after it is the next year's winter */
  int year = 2026;
  CHECK(!strcmp(season_of(11, 0, &year), "FALL") && year == 2026, "December is in the autumn season");
  CHECK(!strcmp(season_of(11, 1, &year), "WINTER") && year == 2027, "after it: winter, of the next year");
  CHECK(!strcmp(season_of(0, 1, &year), "SPRING") && year == 2027, "January: spring comes next, the same year");
  time_t t = time(NULL);
  struct tm *tm = localtime(&t);
  char want[80];
  year = tm->tm_year + 1900;
  const char *season = season_of(tm->tm_mon, 1, &year);
  snprintf(want, sizeof want, "season:%s,seasonYear:%d,status:NOT_YET_RELEASED,", season, year);
  anilist_row(AL_ROW_NEXT_SEASON, "", on_list, NULL);
  CHECK(strstr(sentBody, want), "\"Coming next season\" asks for the next season");
  answer(200, "{\"data\":{\"Page\":{\"media\":[]}}}");

  /* a title's recommendations and a studio's titles: the adult ones are left out */
  calls = 0;
  anilist_row(AL_ROW_RECS_FOR, "11617", on_list, NULL);
  CHECK(strstr(sentBody, "isAdult"), "the recommendations say which are adult");
  answer(200,
         "{\"data\":{\"Media\":{\"recommendations\":{\"nodes\":[{\"mediaRecommendation\":{\"id\":1,\"isAdult\":true}},"
         "{\"mediaRecommendation\":{\"id\":2,\"isAdult\":false}},{\"mediaRecommendation\":null}]}}}}");
  CHECK(calls == 1 && listed == 1 && !strcmp(firstId, "anilist:2"), "an adult recommendation is left out");
  calls = 0;
  anilist_row(AL_ROW_STUDIO, "Passione", on_list, NULL);
  CHECK(strstr(sentBody, "isAdult"), "a studio's titles say which are adult");
  answer(200, "{\"data\":{\"Studio\":{\"media\":{\"nodes\":[{\"id\":3,\"isAdult\":true},{\"id\":4}]}}}}");
  CHECK(calls == 1 && listed == 1 && !strcmp(firstId, "anilist:4"), "an adult title of the studio is left out");

  printf("%d checks, %d failed\n", checks, fails);
  return fails != 0;
}

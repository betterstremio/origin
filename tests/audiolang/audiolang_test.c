/* The original-language lookup (core/audiolang.c) with the store, TMDB and the ids' maps stood in for: which title an id
   is asked for, and that an anime id (Kitsu, MAL) is asked for only through the IMDb id its details gave. */
#include "core/anime_map.h"
#include "core/app.h"
#include "core/audiolang.h"
#include "core/net.h"
#include "core/store.h"
#include "core/subs.h"
#include "core/tmdb.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(c)                                                  \
  do {                                                            \
    if (!(c)) {                                                   \
      fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c);       \
      fails++;                                                    \
    }                                                             \
  } while (0)

/* ---- the stand-ins ---- */
static cJSON *root;
static char lastPath[128];
static int asked;
static NetCb pendCb;
static void *pendUd;
const char *store_get(const char *key, const char *def) {
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(root, key);
  return cJSON_IsString(v) ? v->valuestring : def;
}
cJSON *store_node(const char *key) {
  return cJSON_GetObjectItemCaseSensitive(root, key);
}
int store_set_node(const char *key, cJSON *node) {
  if (cJSON_GetObjectItemCaseSensitive(root, key) == node)
    return 1;
  cJSON_DeleteItemFromObjectCaseSensitive(root, key);
  cJSON_AddItemToObject(root, key, node);
  return 1;
}
static double nowSec = 1000;
double app_now(void) {
  return nowSec;
}
const char *anime_map_imdb(int alid) {
  return alid == 16498 ? "tt2560140" : NULL;
}
const char *subs_lang_canon(const char *code, char *out, size_t cap) {
  snprintf(out, cap, "%s", !strcmp(code, "ja") ? "jpn" : !strcmp(code, "ko") ? "kor" : !strcmp(code, "en") ? "eng" : code);
  return out;
}
int best_lang_known(const char *code) {
  return !strcmp(code, "jpn") || !strcmp(code, "kor") || !strcmp(code, "eng");
}
unsigned tmdb_request(const char *path, NetCb cb, void *ud) {
  snprintf(lastPath, sizeof lastPath, "%s", path);
  asked++;
  pendCb = cb;
  pendUd = ud;
  return 1;
}
static void answer(const char *json) {
  NetCb cb = pendCb;
  pendCb = NULL;
  cb(200, (const unsigned char *)json, strlen(json), pendUd);
}
static void set_setting(const char *k, const char *v) {
  cJSON_DeleteItemFromObjectCaseSensitive(root, k);
  cJSON_AddStringToObject(root, k, v);
}

int main(void) {
  root = cJSON_CreateObject();
  set_setting("enableDefaultAudioTrack", "true");
  set_setting("forceOrigAudio", "true");
  set_setting("defaultAudioTrack", "eng");
  char pri[4], fb[4];

  /* an IMDb id is asked for as it is, an episode's id cut to the title's */
  CHECK(!strcmp(audiolang_original("series", "tt0944947:1:2"), ""));
  CHECK(asked == 1 && !strcmp(lastPath, "/find/tt0944947?external_source=imdb_id"));
  answer("{\"tv_results\":[{\"original_language\":\"en\"}]}");
  CHECK(!strcmp(audiolang_original("series", "tt0944947"), "eng"));

  /* a web page in place of TMDB's answer (a filter's, a sign-in page's) says nothing: asked again later, not kept */
  asked = 0;
  CHECK(!strcmp(audiolang_original("movie", "tt6751668"), "") && asked == 1);
  answer("<html>Service busy</html>");
  CHECK(!cJSON_GetObjectItemCaseSensitive(store_node("origLangs"), "tt6751668"));
  audiolang_original("movie", "tt6751668");
  CHECK(asked == 1);
  nowSec += 3600;
  audiolang_original("movie", "tt6751668");
  CHECK(asked == 2);
  answer("{\"movie_results\":[{\"original_language\":\"ko\"}]}");
  CHECK(!strcmp(audiolang_original("movie", "tt6751668"), "kor"));

  /* a title TMDB does not have yet is asked for again after a day, one whose language is known after a month */
  audiolang_original("movie", "tt9999991");
  answer("{\"movie_results\":[],\"tv_results\":[]}");
  CHECK(!strcmp(audiolang_original("movie", "tt9999991"), "-"));
  double kd =
             cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(store_node("origLangs"), "tt6751668"), 1)->valuedouble,
         nd =
             cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(store_node("origLangs"), "tt9999991"), 1)->valuedouble;
  CHECK(kd - nd == 29);

  /* a Kitsu or MAL id has no lookup, whatever its type, while its details have not said which IMDb title it is */
  asked = 0;
  CHECK(!strcmp(audiolang_original("series", "kitsu:7442"), "-"));
  CHECK(!strcmp(audiolang_original("series", "kitsu:7442:1"), "-"));
  CHECK(!strcmp(audiolang_original("series", "mal:16498"), "-"));
  CHECK(asked == 0);
  audiolang_for("series", "kitsu:7442:1", pri, fb);
  CHECK(!strcmp(pri, "eng") && !fb[0]);

  /* the details of the title say it: the title and its episodes are asked for through the IMDb id */
  audiolang_alias("kitsu:7442", "tt2560140");
  CHECK(!strcmp(audiolang_original("series", "kitsu:7442"), ""));
  CHECK(asked == 1 && !strcmp(lastPath, "/find/tt2560140?external_source=imdb_id"));
  answer("{\"tv_results\":[{\"original_language\":\"ja\"}]}");
  CHECK(!strcmp(audiolang_original("series", "kitsu:7442"), "jpn"));
  CHECK(!strcmp(audiolang_original("series", "kitsu:7442:25"), "jpn"));
  audiolang_for("series", "kitsu:7442:1", pri, fb);
  CHECK(!strcmp(pri, "jpn") && !strcmp(fb, "eng"));
  CHECK(asked == 1); /* (kept: no second request) */

  /* another title whose id only starts the same way is not that title */
  CHECK(!strcmp(audiolang_original("series", "kitsu:74421"), "-"));
  CHECK(!strcmp(audiolang_original("series", "kitsu:744"), "-"));
  CHECK(!strcmp(audiolang_original("series", "mal:7442"), "-"));

  /* ids that are not an IMDb title's (nothing, a word, digits only) are not taken, nor one that names itself an IMDb id */
  audiolang_alias("kitsu:1", "");
  audiolang_alias("kitsu:1", "nm123");
  audiolang_alias("kitsu:1", "tt");
  audiolang_alias("kitsu:1", "tt12x");
  audiolang_alias("", "tt1");
  audiolang_alias("tt5", "tt6");
  audiolang_alias("tmdb:5", "tt6");
  audiolang_alias("anilist:16498", "tt6");
  CHECK(!strcmp(audiolang_original("series", "kitsu:1"), "-"));
  CHECK(!strcmp(audiolang_original("series", "tt5"), "")); /* (its own id: asked as ever) */
  CHECK(!strcmp(lastPath, "/find/tt5?external_source=imdb_id"));
  asked = 0;
  CHECK(!strcmp(audiolang_original("series", "anilist:16498"), "jpn")); /* (through the AniList map, not the alias) */
  CHECK(asked == 0);

  /* the table keeps the last 32: the oldest goes, a repeated id is changed in place */
  char id[32], im[32];
  for (int i = 0; i < 40; i++) {
    snprintf(id, sizeof id, "kitsu:%d", 1000 + i);
    snprintf(im, sizeof im, "tt%d", 9000 + i);
    audiolang_alias(id, im);
  }
  CHECK(!strcmp(audiolang_original("series", "kitsu:1000"), "-")); /* gone */
  asked = 0;
  CHECK(!strcmp(audiolang_original("series", "kitsu:1039"), ""));
  CHECK(asked == 1 && !strcmp(lastPath, "/find/tt9039?external_source=imdb_id"));
  audiolang_alias("kitsu:1039", "tt777");
  answer("{\"tv_results\":[{\"original_language\":\"ko\"}]}");
  CHECK(!strcmp(audiolang_original("series", "kitsu:1039"), "")); /* the IMDb id changed: asked for again */
  CHECK(!strcmp(lastPath, "/find/tt777?external_source=imdb_id"));

  /* Force original language off: nothing is asked, the default stands */
  set_setting("forceOrigAudio", "false");
  asked = 0;
  audiolang_prefetch("series", "kitsu:1038");
  CHECK(asked == 0);
  audiolang_for("series", "kitsu:7442:1", pri, fb);
  CHECK(!strcmp(pri, "eng") && !fb[0]);

  cJSON_Delete(root);
  if (fails) {
    fprintf(stderr, "%d FAILED\n", fails);
    return 1;
  }
  printf("audiolang: ok\n");
  return 0;
}

/* A title's details asked of the addons one after the other: an addon that has none answers {"meta":{}}, and the next
   one is asked. A film that is asked for as a series (an anime special) is found too. */
#include "core/net.h"
#include "core/iptv.h"
#include "core/iptv_lists.h"
#include "core/stremio.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static cJSON *addons;
static NetCb pendCb;
static void *pendUd;
static char pendUrl[256];
static int fromDisk, written;
cJSON *store_branch(const char *key, int create) {
  (void)key;
  (void)create;
  return NULL;
}
cJSON *store_node(const char *key) {
  return !strcmp(key, "addons") ? addons : NULL;
}
const char *store_get(const char *key, const char *fallback) {
  (void)key;
  return fallback;
}
void store_set(const char *key, const char *value) {
  (void)key;
  (void)value;
}
unsigned store_serial(void) {
  return 1;
}
int anime_addon_is_local(const cJSON *ad) {
  (void)ad;
  return 0;
}
cJSON *anime_addons_merge(cJSON *raw) {
  return raw;
}
/* Live TV playlists (core/iptv.c, core/iptv_lists.c, not linked): no playlist channels here */
int iptv_is_id(const char *id) {
  return id && !strncmp(id, "iptv:", 5);
}
int iptv_allowed(const char *channelId) {
  (void)channelId;
  return 1;
}
cJSON *iptv_meta(const char *id) {
  (void)id;
  return NULL;
}
unsigned iptv_meta_rev(void) {
  return 0;
}
const char *T(const char *en) {
  return en;
}
double app_now(void) {
  return 0;
}
void audiolang_alias(const char *id, const char *imdb) {
  (void)id;
  (void)imdb;
}
int cache_file(const char *key, long maxAge, char *path, size_t cap) {
  (void)key;
  (void)maxAge;
  snprintf(path, cap, "disk");
  return fromDisk;
}
int cache_known(const char *key, long maxAge) {
  (void)key;
  (void)maxAge;
  return 0;
}
void cache_write(const char *key, const unsigned char *data, size_t n) {
  (void)key;
  (void)data;
  (void)n;
  written++;
}
cJSON *net_json(const unsigned char *body) {
  return cJSON_Parse((const char *)body);
}
void net_json_free(cJSON *j) {
  cJSON_Delete(j);
}
unsigned net_get(const char *url, NetCb cb, void *ud) {
  snprintf(pendUrl, sizeof pendUrl, "%s", url);
  pendCb = cb;
  pendUd = ud;
  return 1;
}
unsigned net_get_bg_max(const char *url, int timeoutMs, size_t maxBody, NetCb cb, void *ud) {
  (void)timeoutMs;
  (void)maxBody;
  return net_get(url, cb, ud);
}
unsigned net_file(const char *path, NetCb cb, void *ud) {
  return net_get(path, cb, ud);
}
static char got[64];
static int calls;
static void on_got(cJSON *m, void *ud) {
  (void)ud;
  const cJSON *n = cJSON_GetObjectItem(m, "name");
  snprintf(got, sizeof got, "%s", !m ? "none" : cJSON_IsString(n) ? n->valuestring : "empty");
  calls++;
}
static void answer_st(const char *from, int status, const char *body) {
  assert(strstr(pendUrl, from));
  NetCb cb = pendCb;
  pendCb = NULL;
  pendUrl[0] = 0;
  cb(status, (const unsigned char *)body, strlen(body), pendUd);
}
static void answer(const char *from, const char *body) {
  answer_st(from, 200, body);
}
#define EMPTY "{\"meta\":{}}"
#define FILM "{\"meta\":{\"id\":\"tt1\",\"type\":\"movie\",\"name\":\"A film\"}}"

int main(void) {
  addons = cJSON_Parse("[{\"transportUrl\":\"https://one.test/manifest.json\",\"manifest\":{\"id\":\"one\","
                       "\"resources\":[\"meta\"],\"types\":[\"movie\"]}}]");
  assert(addons);
  /* the first addon has nothing: the next is asked, and only its answer is kept */
  sb_meta("movie", "tt1", on_got, NULL);
  answer("one.test", EMPTY);
  assert(!calls && !written);
  answer("cinemeta", FILM);
  assert(calls == 1 && !strcmp(got, "A film") && written == 1);
  /* nobody has it: the caller is told so */
  sb_meta("movie", "tt2", on_got, NULL);
  answer("one.test", EMPTY);
  answer("cinemeta", EMPTY);
  assert(calls == 2 && !strcmp(got, "none") && !pendCb && !sb_meta_cached("movie", "tt2"));
  /* an empty answer an older build kept on the disk: not shown, the addons are asked */
  fromDisk = 1;
  sb_meta("movie", "tt3", on_got, NULL);
  answer("disk", EMPTY);
  assert(calls == 2);
  answer("one.test", FILM);
  assert(calls == 3 && !strcmp(got, "A film"));
  /* no series of this id at Cinemeta: it is a film, and its details come */
  fromDisk = 0;
  sb_meta("series", "tt4", on_got, NULL);
  answer("/meta/series/tt4", "{}");
  assert(calls == 3);
  answer("one.test/meta/movie/tt4", EMPTY);
  answer("/meta/movie/tt4", FILM);
  assert(calls == 4 && !strcmp(got, "A film"));
  /* neither: told once, and it ends there */
  sb_meta("series", "tt5", on_got, NULL);
  answer("/meta/series/tt5", "{}");
  answer("one.test/meta/movie/tt5", EMPTY);
  answer("/meta/movie/tt5", "{}");
  assert(calls == 5 && !strcmp(got, "none") && !pendCb);
  /* Cinemeta did not answer: it may well be a series, and no film is asked for */
  sb_meta("series", "tt6", on_got, NULL);
  answer_st("/meta/series/tt6", 503, "");
  assert(calls == 6 && !strcmp(got, "none") && !pendCb);
  /* the title turns into the film; one with episodes stays what it is */
  Item it = { .id = "tt4", .type = "series" };
  cJSON *film = cJSON_Parse("{\"id\":\"tt4\",\"type\":\"movie\"}"),
        *show = cJSON_Parse("{\"id\":\"tt4\",\"type\":\"series\",\"videos\":[{\"id\":\"tt4:1:1\"}]}");
  assert(!sb_meta_film(&it, show) && !strcmp(it.type, "series"));
  assert(!sb_meta_film(&it, NULL) && !strcmp(it.type, "series"));
  assert(sb_meta_film(&it, film) && !strcmp(it.type, "movie"));
  cJSON_Delete(film);
  cJSON_Delete(show);
  cJSON_Delete(addons);
  puts("title details passed");
  return 0;
}

/* A title's details asked of the addons one after the other: an addon that has none answers {"meta":{}}, and the next
   one is asked. */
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
static double now;
double app_now(void) {
  return now;
}
void audiolang_alias(const char *id, const char *imdb) {
  (void)id;
  (void)imdb;
}
static int oldCopy; /* a copy on disk that is older than any limit */
int cache_file(const char *key, long maxAge, char *path, size_t cap) {
  (void)key;
  (void)maxAge;
  snprintf(path, cap, "disk");
  return maxAge ? fromDisk : oldCopy;
}
int cache_known(const char *key, long maxAge) {
  (void)key;
  (void)maxAge;
  if (!maxAge)
    return oldCopy;
  return 0;
}
static char onDisk[600]; /* the last copy written to the disk */
void cache_write(const char *key, const unsigned char *data, size_t n) {
  (void)key;
  snprintf(onDisk, sizeof onDisk, "%.*s", (int)n, (const char *)data);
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
static void answer_st(const char *from, int st, const char *body) {
  assert(strstr(pendUrl, from));
  NetCb cb = pendCb;
  pendCb = NULL;
  pendUrl[0] = 0;
  cb(st, (const unsigned char *)body, strlen(body), pendUd);
}
static void answer(const char *from, const char *body) {
  answer_st(from, 200, body);
}
#define EMPTY "{\"meta\":{}}"
#define FILM "{\"meta\":{\"id\":\"tt1\",\"type\":\"movie\",\"name\":\"A film\"}}"

/* a series whose addon gives no episodes (it is new, or that addon's source failed for a moment) */
#define BARE \
  "{\"meta\":{\"id\":\"tt70\",\"type\":\"series\",\"name\":\"Own words\",\"videos\":[]},\"cacheMaxAge\":86400}"
#define SHOW \
  "{\"meta\":{\"id\":\"tt70\",\"type\":\"series\",\"name\":\"A show\",\"videos\":[{\"id\":\"tt70:1:1\",\"season\":1,\"episode\":1}]}}"
static int episodes(const char *id) {
  return cJSON_GetArraySize(cJSON_GetObjectItem(sb_meta_cached("series", id), "videos"));
}
static void no_episodes(void) {
  cJSON *was = addons;
  addons = cJSON_Parse("[{\"transportUrl\":\"https://one.test/manifest.json\",\"manifest\":{\"id\":\"one\","
                       "\"resources\":[\"meta\"],\"types\":[\"series\"]}}]");
  fromDisk = 0;
  calls = 0;
  /* the next one's episodes, under the first one's words; the copy on disk has both, and not its cacheMaxAge */
  sb_meta("series", "tt70", on_got, NULL);
  answer("one.test", BARE);
  assert(!calls);
  answer("cinemeta", SHOW);
  assert(calls == 1 && !strcmp(got, "Own words") && episodes("tt70") == 1);
  assert(strstr(onDisk, "Own words") && strstr(onDisk, "tt70:1:1") && !strstr(onDisk, "cacheMaxAge"));
  /* nobody has any: shown as it is, once */
  sb_meta("series", "tt71", on_got, NULL);
  answer("one.test", BARE);
  answer("cinemeta", EMPTY);
  assert(calls == 2 && !strcmp(got, "Own words") && !episodes("tt71") && !strstr(onDisk, "cacheMaxAge"));
  /* a copy on disk without episodes is not what is shown while there is an addon to ask */
  fromDisk = 1;
  sb_meta("series", "tt72", on_got, NULL);
  answer("disk", BARE);
  assert(calls == 2);
  answer("one.test", SHOW);
  assert(calls == 3 && !strcmp(got, "A show") && episodes("tt72") == 1);
  /* one with them stays when the addon forgets them for a moment */
  sb_meta("series", "tt73", on_got, NULL);
  answer("disk", SHOW);
  assert(calls == 4 && episodes("tt73") == 1);
  answer("one.test", BARE);
  answer("cinemeta", EMPTY);
  assert(calls == 4 && episodes("tt73") == 1);
  /* and offline it is better than nothing */
  sb_meta("series", "tt74", on_got, NULL);
  answer("disk", BARE);
  answer_st("one.test", 0, "");
  answer_st("cinemeta", 0, "");
  assert(calls == 5 && !strcmp(got, "Own words"));
  fromDisk = 0;
  cJSON_Delete(addons);
  addons = was;
}

static char *goneType, *goneId;
static void on_gone(cJSON *m, void *ud) {
  on_got(m, ud);
  strcpy(goneType, "x");
  strcpy(goneId, "x");
}
/* the kept copies when nobody answers, and in an app that stays open for days */
static void days(void) {
  cJSON *was = addons;
  addons = cJSON_Parse("[]");
  fromDisk = 0;
  oldCopy = 1;
  calls = 0;
  int w = written;
  /* no network: the copy on disk is shown, however old */
  sb_meta("series", "tt80", on_got, NULL);
  answer_st("cinemeta", 0, "");
  assert(!calls);
  answer("disk", SHOW);
  assert(calls == 1 && !strcmp(got, "A show") && episodes("tt80") == 1 && written == w);
  /* it counts as old: the next visit shows it, and asks */
  sb_meta("series", "tt80", on_got, NULL);
  assert(calls == 2 && pendCb);
  answer("cinemeta", SHOW);
  assert(calls == 2 && !pendCb && written == w + 1);
  /* an addon that says it has nothing is believed */
  sb_meta("movie", "tt81", on_got, NULL);
  answer("cinemeta", EMPTY);
  assert(calls == 3 && !strcmp(got, "none") && !pendCb);
  /* half an hour later nothing is asked; two hours later it is, once */
  now += 1800;
  sb_meta("series", "tt80", on_got, NULL);
  assert(calls == 4 && !pendCb);
  now += 7200;
  sb_meta("series", "tt80", on_got, NULL);
  assert(calls == 5 && pendCb);
  answer_st("cinemeta", 0, "");
  sb_meta("series", "tt80", on_got, NULL);
  assert(calls == 6 && !pendCb && episodes("tt80") == 1);
  /* after a night too: what there is is shown, and asked for again */
  now += 50000;
  {
    char type[] = "series", id[] = "tt80"; /* (a caller that lets go of them when it is told) */
    goneType = type;
    goneId = id;
    sb_meta(type, id, on_gone, NULL);
  }
  assert(calls == 7 && !strcmp(got, "A show"));
  answer("cinemeta",
         "{\"meta\":{\"id\":\"tt80\",\"name\":\"New\",\"videos\":[{\"id\":\"tt80:1:1\"},{\"id\":\"tt80:1:2\"}]}}");
  assert(calls == 7 && episodes("tt80") == 2);
  /* one addon says it does not know it, the one that does is down: the old copy */
  cJSON_Delete(addons);
  addons = cJSON_Parse("[{\"transportUrl\":\"https://one.test/manifest.json\",\"manifest\":{\"id\":\"one\","
                       "\"resources\":[\"meta\"],\"types\":[\"series\"]}}]");
  sb_meta("series", "tt82", on_got, NULL);
  answer_st("one.test", 404, "");
  answer_st("cinemeta", 503, "");
  answer("disk", SHOW);
  assert(calls == 8 && !strcmp(got, "A show") && episodes("tt82") == 1);
  oldCopy = 0;
  cJSON_Delete(addons);
  addons = was;
}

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
  no_episodes();
  days();
  cJSON_Delete(addons);
  puts("title details passed");
  return 0;
}

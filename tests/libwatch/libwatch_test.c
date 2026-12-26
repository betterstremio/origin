/* The watched badge of a series whose episode list left memory: the kept answer is asked for every card in every
   frame, so it must not read the library again until the store moves or its next episode airs. */
#include "core/net.h"
#include "core/iptv.h"
#include "core/iptv_lists.h"
#include "core/stremio.h"
#include "core/upnext.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static cJSON *lib;
static unsigned serial = 1;
static int libReads;
static NetCb pendCb;
static void *pendUd;
cJSON *store_branch(const char *key, int create) {
  (void)create;
  if (!strcmp(key, "lib")) {
    libReads++;
    return lib;
  }
  return NULL;
}
cJSON *store_node(const char *key) {
  return !strcmp(key, "lib") ? lib : NULL;
}
int store_set_node(const char *key, cJSON *n) {
  (void)key;
  (void)n;
  serial++;
  return 1;
}
void store_touch_lazy(void) {
  serial++;
}
void nv_push_soon(void) {}
int sp_local_only(void) {
  return 0;
}
unsigned net_post_json(const char *url, const char *json, NetCb cb, void *ud) {
  (void)url;
  (void)json;
  (void)cb;
  (void)ud;
  return 0;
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
  return serial;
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
  (void)path;
  (void)cap;
  return 0;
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
}
cJSON *net_json(const unsigned char *body) {
  return cJSON_Parse((const char *)body);
}
void net_json_free(cJSON *j) {
  cJSON_Delete(j);
}
unsigned net_get(const char *url, NetCb cb, void *ud) {
  (void)url;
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
  (void)path;
  (void)cb;
  (void)ud;
  return 0;
}
static void meta_cb(cJSON *m, void *ud) {
  (void)m;
  (void)ud;
}
/* the title's metadata comes from the (stubbed) addon and lands in the app's memory */
static void load_meta(const char *id, const char *videos) {
  char body[2048];
  snprintf(body, sizeof body,
           "{\"meta\":{\"id\":\"%s\",\"type\":\"series\",\"status\":\"Continuing\",\"videos\":[%s]}}", id, videos);
  pendCb = NULL;
  sb_meta("series", id, meta_cb, NULL);
  assert(pendCb);
  pendCb(200, (const unsigned char *)body, strlen(body), pendUd);
}
static int caught(void) {
  Item it = { .id = "tt0000001", .type = "series" };
  return lib_item_caught_up(&it);
}

/* a talk show of 1300 episodes watched up to number 1200: read as such, and one more marked keeps the rest */
static void long_series(void) {
  enum { N = 1300 };
  cJSON *videos = cJSON_CreateArray();
  static int f[N];
  char id[32];
  for (int i = 0; i < N; i++) {
    cJSON *v = cJSON_CreateObject();
    snprintf(id, sizeof id, "tt9:1:%d", i + 1);
    cJSON_AddStringToObject(v, "id", id);
    cJSON_AddNumberToObject(v, "season", 1);
    cJSON_AddNumberToObject(v, "episode", i + 1);
    cJSON_AddStringToObject(v, "released", "2020-01-01T00:00:00.000Z");
    cJSON_AddItemToArray(videos, v);
    f[i] = i < 1200;
  }
  char *bits = sb_watched_bits(videos, f);
  cJSON *l = cJSON_Parse("{\"_id\":\"tt9\",\"type\":\"series\",\"state\":{}}");
  cJSON *s = cJSON_GetObjectItem(l, "state");
  cJSON_AddStringToObject(s, "watched", bits);
  free(bits);
  const char *one[1] = { "tt9:1:1201" };
  lib_set_eps_watched(l, videos, one, 1, 1);
  f[1200] = 1;
  bits = sb_watched_bits(videos, f);
  assert(!strcmp(cJSON_GetObjectItem(s, "watched")->valuestring, bits));
  free(bits);
  assert(!lib_series_watched(l, videos));
  lib_set_series_aired(l, videos, 1); /* Watched on the whole series: all of it, and the button then offers to undo */
  assert(lib_series_watched(l, videos));
  lib_set_series_aired(l, videos, 0);
  assert(!sb_watched_bits_any(cJSON_GetObjectItem(s, "watched")->valuestring));
  cJSON_Delete(l);
  cJSON_Delete(videos);
}

int main(void) {
  lib = cJSON_Parse("{\"tt0000001\":{\"_id\":\"tt0000001\",\"type\":\"series\",\"_mtime\":\"2026-01-01T00:00:00Z\","
                    "\"state\":{\"watchedEpisodes\":[\"tt0000001:1:1\",\"tt0000001:1:2\"]}}}");
  assert(lib);
  /* two aired episodes, both seen, and a third out in 2 s */
  char videos[512], when[32];
  time_t at = time(NULL) + 2;
  strftime(when, sizeof when, "%Y-%m-%dT%H:%M:%S.000Z", gmtime(&at));
  snprintf(videos, sizeof videos,
           "{\"id\":\"tt0000001:1:1\",\"season\":1,\"episode\":1,\"released\":\"2020-01-01T00:00:00.000Z\"},"
           "{\"id\":\"tt0000001:1:2\",\"season\":1,\"episode\":2,\"released\":\"2020-01-08T00:00:00.000Z\"},"
           "{\"id\":\"tt0000001:1:3\",\"season\":1,\"episode\":3,\"released\":\"%s\"}",
           when);
  load_meta("tt0000001", videos);
  assert(caught() == 1);
  /* 40 other titles push its list out of memory */
  for (int i = 2; i < 42; i++) {
    char id[16];
    snprintf(id, sizeof id, "tt%07d", i);
    load_meta(id, "");
  }
  assert(caught() == 1); /* the kept answer */
  int reads = libReads;
  for (int i = 0; i < 100; i++)
    assert(caught() == 1);
  assert(libReads == reads); /* asked again, nothing moved: the library is not read */
  serial++;
  assert(caught() == 1 && libReads > reads); /* the store moved: looked at again, still the same */
  /* the title itself changed (another device marked an episode unwatched): the kept answer ends */
  cJSON *st = cJSON_GetObjectItem(cJSON_GetObjectItem(lib, "tt0000001"), "state");
  cJSON_DeleteItemFromArray(cJSON_GetObjectItem(st, "watchedEpisodes"), 1);
  serial++;
  assert(caught() == 0);
  /* kept again, then its next episode airs: the kept answer no longer holds */
  cJSON_AddItemToArray(cJSON_GetObjectItem(st, "watchedEpisodes"), cJSON_CreateString("tt0000001:1:2"));
  serial++;
  load_meta("tt0000001", videos);
  assert(caught() == 1);
  for (int i = 2; i < 42; i++) {
    char id[16];
    snprintf(id, sizeof id, "tt%07d", i);
    load_meta(id, "");
  }
  assert(caught() == 1);
  while (time(NULL) <= at)
    sleep(1);
  assert(caught() == 0);
  cJSON_Delete(lib);
  lib = NULL;
  long_series();
  puts("library watched badge passed");
  return 0;
}

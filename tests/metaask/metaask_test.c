/* A title's details asked of the addons one after the other: an addon that has none answers {"meta":{}}, and the next
   one is asked. */
#include "core/addons.h"
#include "core/net.h"
#include "core/iptv.h"
#include "core/iptv_lists.h"
#include "core/stremio.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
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
static void answer(const char *from, const char *body) {
  assert(strstr(pendUrl, from));
  NetCb cb = pendCb;
  pendCb = NULL;
  pendUrl[0] = 0;
  cb(200, (const unsigned char *)body, strlen(body), pendUd);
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
  /* episodes whose ids do not fit have stand-ins: cut, all of them would ask for the same streams. Those too long to be
     asked for are left out */
  static char b[20000];
  for (fromDisk = 0; fromDisk < 2; fromDisk++) { /* (from the addon, and from the copy on disk) */
    snprintf(
        b, sizeof b,
        "{\"meta\":{\"id\":\"tt%d\",\"name\":\"Long\",\"behaviorHints\":{\"defaultVideoId\":\"%09000d\"},\"videos\":[{\"id\":\"%080d\"}"
        ",{\"id\":\"%079d\"},null,{\"id\":\"%081d\"},{\"id\":\"%09000d\"}]}}",
        20 + fromDisk, 1, 1, 7, 2, 3);
    const char *id = fromDisk ? "tt21" : "tt20";
    sb_meta("movie", id, on_got, NULL);
    answer(fromDisk ? "disk" : "one.test", b);
    const cJSON *m = sb_meta_cached("movie", id), *v = cJSON_GetObjectItem(m, "videos");
    assert(!strcmp(got, "Long") && cJSON_GetArraySize(v) == 4);
    assert(strlen(cJSON_GetObjectItem(cJSON_GetArrayItem(v, 1), "id")->valuestring) == 79);
    for (int i = 0; i < 4; i += 3) {
      const char *in = cJSON_GetObjectItem(cJSON_GetArrayItem(v, i), "id")->valuestring;
      char want[100], *full = addon_id_full(in);
      snprintf(want, sizeof want, "%0*d", i ? 81 : 80, i ? 2 : 1);
      assert(strlen(in) < 80 && full && !strcmp(full, want));
      free(full);
    }
    assert(cJSON_GetObjectItem(m, "behaviorHints") &&
           !cJSON_GetObjectItem(cJSON_GetObjectItem(m, "behaviorHints"), "defaultVideoId"));
  }
  /* a title with a long id: asked for by the id itself, found again by it and by its stand-in; its own video has the
     title's stand-in, also when it would fit a video's place */
  char id[71], sid[64], url[200];
  snprintf(id, sizeof id, "%070d", 5);
  addon_id_short(id, sid, sizeof sid);
  snprintf(url, sizeof url, "one.test/meta/movie/%s.json", id);
  snprintf(b, sizeof b, "{\"meta\":{\"id\":\"%s\",\"name\":\"Bridge\",\"videos\":[{\"id\":\"%s\"}]}}", id, id);
  fromDisk = 0;
  sb_meta("movie", id, on_got, NULL);
  char *full = addon_full(pendUrl);
  assert(full && strstr(full, url));
  free(full);
  answer("one.test", b);
  const cJSON *m = sb_meta_cached("movie", sid);
  assert(m && m == sb_meta_cached("movie", id) && !strcmp(got, "Bridge"));
  assert(!strcmp(cJSON_GetObjectItem(cJSON_GetArrayItem(cJSON_GetObjectItem(m, "videos"), 0), "id")->valuestring, sid));
  cJSON_Delete(addons);
  puts("title details passed");
  return 0;
}

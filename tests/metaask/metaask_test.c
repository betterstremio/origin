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
static struct {
  NetCb cb;
  void *ud;
  char url[256];
} pend[8]; /* the requests that are out, the oldest first */
static int npend;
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
  assert(npend < 8);
  snprintf(pend[npend].url, sizeof pend[npend].url, "%s", url);
  pend[npend].cb = cb;
  pend[npend++].ud = ud;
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
  int i = 0;
  while (i < npend && !strstr(pend[i].url, from))
    i++;
  assert(i < npend);
  NetCb cb = pend[i].cb;
  void *ud = pend[i].ud;
  npend--;
  memmove(pend + i, pend + i + 1, (size_t)(npend - i) * sizeof *pend);
  cb(body ? 200 : 0, (const unsigned char *)(body ? body : ""), body ? strlen(body) : 0, ud);
}
#define EMPTY "{\"meta\":{}}"
#define FILM "{\"meta\":{\"id\":\"tt1\",\"type\":\"movie\",\"name\":\"A film\"}}"
#define OWN "{\"meta\":{\"id\":\"tt1\",\"type\":\"movie\",\"name\":\"Its own words\"}}"
static const char *kept(const char *id) {
  return cJSON_GetStringValue(cJSON_GetObjectItem(sb_meta_cached("movie", id), "name"));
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
  assert(calls == 2 && !strcmp(got, "none") && !npend && !sb_meta_cached("movie", "tt2"));
  /* an empty answer an older build kept on the disk: not shown, the addons are asked */
  fromDisk = 1;
  sb_meta("movie", "tt3", on_got, NULL);
  answer("disk", EMPTY);
  assert(calls == 2);
  answer("one.test", FILM);
  assert(calls == 3 && !strcmp(got, "A film") && !npend);
  fromDisk = 0;
  /* the first addon hangs: after three seconds the next is asked as well, and its details are shown */
  sb_meta("movie", "tt4", on_got, NULL);
  now = 2.9;
  sb_meta_tick();
  assert(npend == 1);
  now = 3;
  sb_meta_tick();
  sb_meta_tick();
  assert(npend == 2 && calls == 3);
  answer("cinemeta", FILM);
  assert(calls == 4 && !strcmp(got, "A film") && npend == 1);
  now = 20;
  sb_meta_tick();
  answer("one.test", NULL); /* (its time-out changes nothing) */
  assert(calls == 4 && !npend && sb_meta_cached("movie", "tt4"));
  /* late, but before the next one: the order holds, and the other's answer is let go */
  sb_meta("movie", "tt5", on_got, NULL);
  now = 24;
  sb_meta_tick();
  answer("one.test", OWN);
  assert(calls == 5 && !strcmp(got, "Its own words") && npend == 1);
  answer("cinemeta", FILM);
  assert(calls == 5 && !npend && !strcmp(kept("tt5"), "Its own words"));
  /* later still: nobody is told again, and its details are the ones kept for the next visit */
  sb_meta("movie", "tt6", on_got, NULL);
  now = 28;
  sb_meta_tick();
  answer("cinemeta", FILM);
  answer("one.test", OWN);
  assert(calls == 6 && !strcmp(got, "A film") && !npend && !strcmp(kept("tt6"), "Its own words"));
  /* late, and then without details: the answer of the next is still waited for; when both have none it is said once */
  sb_meta("movie", "tt7", on_got, NULL);
  now = 32;
  sb_meta_tick();
  answer("one.test", EMPTY);
  assert(calls == 6 && npend == 1);
  answer("cinemeta", EMPTY);
  assert(calls == 7 && !strcmp(got, "none") && !npend);
  cJSON_Delete(addons);
  puts("title details passed");
  return 0;
}

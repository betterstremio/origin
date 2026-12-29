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
  /* the score and the year in one form: no "N/A", no 0, a comma read as a point, a whole date as its year */
  static const char *const facts[][3] = { { "\"8.1\"", "2024", "2024   IMDb 8.1" },
                                          { "7.45", "2019-", "2019-   IMDb 7.5" },
                                          { "\"8,1\"", "2024-05-01", "2024   IMDb 8.1" },
                                          { "\"8/10\"", "2019-2024", "2019-2024   IMDb 8.0" },
                                          { "\"N/A\"", "2024", "2024" },
                                          { "0", "2024", "2024" },
                                          { "\"0.0\"", "2024", "2024" },
                                          { "\"81/100\"", "2024", "2024" },
                                          { "\"\"", "2024", "2024" },
                                          { "null", "2024", "2024" },
                                          { "null", "2024-05-01T00:00:00.000Z", "2024" },
                                          { "null", "2024-05-01 (Japan)", "2024-05-01 (Japan)" } };
  fromDisk = 0;
  for (size_t i = 0; i < sizeof facts / sizeof *facts; i++) {
    char id[16], body[200], line[80];
    snprintf(id, sizeof id, "tt5%zu", i);
    snprintf(body, sizeof body, "{\"meta\":{\"id\":\"%s\",\"name\":\"F\",\"releaseInfo\":\"%s\",\"imdbRating\":%s}}",
             id, facts[i][1], facts[i][0]);
    cJSON *raw = cJSON_Parse(body);
    sb_meta_line(cJSON_GetObjectItem(raw, "meta"), line, sizeof line); /* (a catalogue's card) */
    assert(!strcmp(line, facts[i][2]));
    cJSON_Delete(raw);
    sb_meta("movie", id, on_got, NULL);
    answer("one.test", body);
    const cJSON *m = sb_meta_cached("movie", id), *r = cJSON_GetObjectItem(m, "imdbRating");
    const char *im = strstr(facts[i][2], "IMDb ");
    assert(im ? cJSON_IsString(r) && !strcmp(r->valuestring, im + 5) : !r);
    assert(!strncmp(cJSON_GetObjectItem(m, "releaseInfo")->valuestring, facts[i][2],
                    strlen(cJSON_GetObjectItem(m, "releaseInfo")->valuestring)));
  }
  /* a year sent as a number, not as text */
  const char *num = "{\"meta\":{\"id\":\"tt599\",\"name\":\"F\",\"releaseInfo\":2024}}";
  char said[80];
  cJSON *raw = cJSON_Parse(num);
  sb_meta_line(cJSON_GetObjectItem(raw, "meta"), said, sizeof said);
  assert(!strcmp(said, "2024"));
  cJSON_Delete(raw);
  sb_meta("movie", "tt599", on_got, NULL);
  answer("one.test", num);
  const cJSON *year = cJSON_GetObjectItem(sb_meta_cached("movie", "tt599"), "releaseInfo");
  assert(cJSON_IsString(year) && !strcmp(year->valuestring, "2024"));
  /* what the addon sent (after its name), the field looked at, and what the pages get: "" nothing */
  static const char *const forms[][3] = {
    { "\"year\":2015", "releaseInfo", "\"2015\"" },
    { "\"released\":\"1999-03-31T00:00:00.000Z\"", "releaseInfo", "\"1999\"" },
    { "\"released\":\"soon\"", "releaseInfo", "" },
    { "\"releaseInfo\":\"N/A\",\"year\":2001", "releaseInfo", "\"2001\"" },
    { "\"runtime\":\"102\"", "runtime", "\"102 min\"" },
    { "\"runtime\":102", "runtime", "\"102 min\"" },
    { "\"runtime\":\"01:42:00\"", "runtime", "\"1h 42min\"" },
    { "\"runtime\":\"00:24:30\"", "runtime", "\"24 min\"" },
    { "\"runtime\":\"2h 5m\"", "runtime", "\"2h 5m\"" },
    { "\"runtime\":\"0\"", "runtime", "" },
    { "\"runtime\":\"17S min\"", "runtime", "" },
    { "\"releaseInfo\":\"2026-2026\"", "releaseInfo", "\"2026\"" },
    { "\"releaseInfo\":\"2026\xe2\x80\x93"
      "2026\"",
      "releaseInfo", "\"2026\"" },
    { "\"releaseInfo\":\"2020-2026\"", "releaseInfo", "\"2020-2026\"" },
    { "\"runtime\":0", "runtime", "" },
    { "\"runtime\":\"N/A\"", "runtime", "" },
    { "\"genre\":[\"Drama\",\"\",\"Crime\"]", "genres", "[\"Drama\",\"Crime\"]" },
    { "\"genres\":\"Drama, Crime\"", "genres", "[\"Drama\",\"Crime\"]" },
    { "\"genres\":[{\"id\":18,\"name\":\"Drama\"},{\"id\":80,\"name\":\"Crime\"}]", "genres", "[\"Drama\",\"Crime\"]" },
    { "\"cast\":\"Ann One, Bob Two\"", "cast", "[\"Ann One\",\"Bob Two\"]" },
    { "\"director\":[{\"name\":\"Ann One\"}]", "director", "[\"Ann One\"]" },
    { "\"cast\":[\"N/A\"]", "cast", "[]" },
    { "\"cast\":[\"Sammy Davis, Jr.\"]", "cast", "[\"Sammy Davis, Jr.\"]" },
    { "\"country\":\"N/A\"", "country", "" },
  };
  for (size_t i = 0; i < sizeof forms / sizeof *forms; i++) {
    char id[16], body[300];
    snprintf(id, sizeof id, "tt6%zu", i);
    snprintf(body, sizeof body, "{\"meta\":{\"id\":\"%s\",\"name\":\"F\",%s}}", id, forms[i][0]);
    sb_meta("movie", id, on_got, NULL);
    answer("one.test", body);
    const cJSON *f = cJSON_GetObjectItem(sb_meta_cached("movie", id), forms[i][1]);
    char *have = f ? cJSON_PrintUnformatted(f) : NULL;
    if (strcmp(have ? have : "", forms[i][2])) {
      printf("%s: %s\n", forms[i][0], have ? have : "nothing");
      return 1;
    }
    cJSON_free(have);
  }
  cJSON_Delete(addons);
  puts("title details passed");
  return 0;
}

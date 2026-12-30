/* The watched badge of a series whose episode list left memory: the kept answer is asked for every card in every
   frame, so it must not read the library again until the store moves or its next episode airs. And Continue Watching:
   the series whose next episode is not out yet, after what can be played, until it airs. */
#include "core/addons.h"
#include "core/net.h"
#include "core/iptv.h"
#include "core/iptv_lists.h"
#include "core/stremio.h"
#include "core/upnext.h"
#include <SDL2/SDL.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static cJSON *lib, *dismissed, *addons;
static const char *cwUpcoming;
static int cwStale;
static unsigned serial = 1;
static int libReads;
static char *pendUrl; /* as it goes out */
static NetCb pendCb;
static void *pendUd;
cJSON *store_branch(const char *key, int create) {
  (void)create;
  if (!strcmp(key, "lib")) {
    libReads++;
    return lib;
  }
  return !strcmp(key, "cwDismissed") ? dismissed : NULL;
}
cJSON *store_node(const char *key) {
  return !strcmp(key, "lib") ? lib : !strcmp(key, "cwDismissed") ? dismissed : !strcmp(key, "addons") ? addons : NULL;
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
  return !strcmp(key, "cwUpcoming") && cwUpcoming ? cwUpcoming : fallback;
}
void app_cw_stale(void) {
  cwStale++;
}
int app_anime_on(void) {
  return 0;
}
int anime_map_alid(const char *imdb) {
  (void)imdb;
  return 0;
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
Uint32 SDL_GetTicks(void) {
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
  free(pendUrl);
  pendUrl = addon_full(url);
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

/* a series with its first episode finished `ago` seconds ago and its second out at `next` */
static void cw_series(const char *id, long ago, time_t next) {
  char when[40], seen[40], b[1024];
  time_t t = time(NULL) - ago;
  strftime(seen, sizeof seen, "%Y-%m-%dT%H:%M:%S.000Z", gmtime(&t));
  strftime(when, sizeof when, "%Y-%m-%dT%H:%M:%S.000Z", gmtime(&next));
  snprintf(b, sizeof b,
           "{\"_id\":\"%s\",\"type\":\"series\",\"name\":\"%s\",\"state\":{\"lastWatched\":\"%s\",\"timeOffset\":0,"
           "\"duration\":1000,\"video_id\":\"%s:1:1\",\"watchedEpisodes\":[\"%s:1:1\"]}}",
           id, id, seen, id, id);
  cJSON_DeleteItemFromObject(lib, id);
  cJSON_AddItemToObject(lib, id, cJSON_Parse(b));
  snprintf(b, sizeof b,
           "{\"id\":\"%s:1:1\",\"season\":1,\"episode\":1,\"released\":\"2020-01-01T00:00:00.000Z\"},"
           "{\"id\":\"%s:1:2\",\"season\":1,\"episode\":2,\"released\":\"%s\"}",
           id, id, when);
  load_meta(id, b);
}
/* the row's titles in order, those still to air in brackets */
static const char *cw_row(int kind) {
  static char out[256];
  ItemList l = { 0 };
  lib_cw_items_k(&l, kind);
  out[0] = 0;
  for (int i = 0; i < l.n; i++) {
    const Item *it = &l.items[i];
    size_t n = strlen(out);
    snprintf(out + n, sizeof out - n, it->airs ? "[%s]" : "%s ", it->id);
    assert(it->up && it->upSe == 1 && it->upEp == 2 && it->progress == 0);
    /* an episode that is not out is nowhere in the item as one to play */
    assert(!strcmp(strrchr(it->videoId, ':'), it->airs ? ":1" : ":2"));
  }
  free(l.items);
  return out;
}
static void upcoming(void) {
  time_t now = time(NULL), soon = now + 3;
  lib = cJSON_CreateObject();
  dismissed = cJSON_CreateObject();
  cw_series("tta", 100, now + 9 * 86400);
  cw_series("ttb", 200, soon);
  cw_series("ttc", 300, now - 86400);
  cw_series("ttd", 400, now + 40 * 86400);
  lib_invalidate();
  assert(!strcmp(cw_row(LIB_CW_ALL | LIB_CW_UPCOMING), "ttc [ttb][tta]"));
  assert(!strcmp(cw_row(LIB_CW_SERIES | LIB_CW_UPCOMING), "ttc [ttb][tta]"));
  assert(!strcmp(cw_row(LIB_CW_MOVIES | LIB_CW_UPCOMING), ""));
  assert(!strcmp(cw_row(LIB_CW_ALL), "ttc ")); /* a list to play from */
  cwUpcoming = "false";
  assert(!strcmp(cw_row(LIB_CW_ALL | LIB_CW_UPCOMING), "ttc "));
  cwUpcoming = NULL;
  assert(!strcmp(cw_row(LIB_CW_ALL | LIB_CW_UPCOMING), "ttc [ttb][tta]"));
  /* it airs: the rows are told once, and it is the next episode, in its own place */
  cwStale = 0;
  lib_cw_tick();
  assert(!cwStale || time(NULL) >= soon);
  while (time(NULL) < soon)
    usleep(100000);
  cwStale = 0;
  lib_cw_tick();
  lib_cw_tick();
  assert(cwStale == 1);
  assert(!strcmp(cw_row(LIB_CW_ALL | LIB_CW_UPCOMING), "ttb ttc [tta]"));
  /* the same with its list out of memory */
  for (int i = 100; i < 142; i++) {
    char id[16];
    snprintf(id, sizeof id, "tt%07d", i);
    load_meta(id, "");
  }
  assert(!strcmp(cw_row(LIB_CW_ALL | LIB_CW_UPCOMING), "ttb ttc [tta]"));
  /* taken out of the row, it stays out (the library moved: the lists are read again) */
  cw_series("ttb", 200, soon);
  cw_series("ttc", 300, now - 86400);
  cw_series("tta", 100, now + 9 * 86400);
  assert(lib_cw_remove("tta"));
  assert(!strcmp(cw_row(LIB_CW_ALL | LIB_CW_UPCOMING), "ttb ttc "));
  /* one from another app, left on an episode (or of a title) whose id is too long to ask for: it cannot go on here */
  static char b[10000];
  for (int i = 0; i < 2; i++) {
    snprintf(
        b, sizeof b,
        "{\"_id\":\"%0*d\",\"type\":\"series\",\"name\":\"Long\",\"state\":{\"timeOffset\":100000,\"duration\":1000000,"
        "\"video_id\":\"%0*d\"}}",
        i ? 9 : 9000, 1, i ? 9000 : 9, 2);
    cJSON_AddItemToObject(lib, i ? "long episode" : "long title", cJSON_Parse(b));
  }
  lib_invalidate();
  assert(!strcmp(cw_row(LIB_CW_ALL | LIB_CW_UPCOMING), "ttb ttc "));
  cJSON_Delete(lib);
  cJSON_Delete(dismissed);
  lib = dismissed = NULL;
}
/* a series whose ids are whole addresses (a bridge to another app's plugins), alike in their first 100 letters: in
   memory they are stand-ins, in the library (the disk, the account) never */
static char T0[3001], E0[4][3001];
static void long_id(char *out, int n, int tail) {
  strcpy(out, "cnc:");
  for (int i = 4; i < n; i++)
    out[i] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_"[(i * 7 + i / 64) % 64];
  snprintf(out + n - 2, 3, "%02d", tail);
}
static void long_load(void) {
  static char body[16000];
  snprintf(body, sizeof body,
           "{\"meta\":{\"id\":\"%s\",\"type\":\"series\",\"videos\":["
           "{\"id\":\"%s\",\"season\":1,\"episode\":1,\"released\":\"2020-01-01T00:00:00.000Z\"},"
           "{\"id\":\"%s\",\"season\":1,\"episode\":2,\"released\":\"2020-01-02T00:00:00.000Z\"},"
           "{\"id\":\"%s\",\"season\":1,\"episode\":3,\"released\":\"2020-01-03T00:00:00.000Z\"}]}}",
           T0, E0[1], E0[2], E0[3]);
  pendCb = NULL;
  sb_meta("series", T0, meta_cb, NULL);
  assert(pendCb);
  pendCb(200, (const unsigned char *)body, strlen(body), pendUd);
}
static void is_whole(const char *standIn, const char *want) {
  char *full = addon_id_full(standIn);
  assert(full && !strcmp(full, want));
  free(full);
}
static void long_ids(int nt, int ne) {
  long_id(T0, nt, 0);
  for (int i = 1; i < 4; i++)
    long_id(E0[i], ne, i);
  lib = cJSON_CreateObject();
  dismissed = cJSON_CreateObject();
  lib_invalidate();
  long_load();
  Item it = { .type = "series", .name = "Bridge" };
  sb_item_id(&it, T0);
  const cJSON *vs = cJSON_GetObjectItem(sb_meta_cached("series", it.id), "videos");
  const char *v[4] = { 0 };
  for (int i = 1; i < 4; i++) {
    v[i] = cJSON_GetObjectItem(cJSON_GetArrayItem(vs, i - 1), "id")->valuestring;
    if (ne >= 80)
      is_whole(v[i], E0[i]);
  }
  /* the first watched to its end, the second half way */
  lib_set_progress(it.id, &it, v[1], 990, 1000, 1);
  snprintf(it.videoId, sizeof it.videoId, "%s", v[1]);
  assert(!lib_is_marked_watched(&it));
  lib_toggle_watched(&it, vs);
  assert(lib_is_marked_watched(&it));
  /* a restart: nothing is known but what the library has */
  for (int turn = 0; turn < 2; turn++) {
    char *kept = cJSON_PrintUnformatted(lib), x[100], y[64];
    assert(strstr(kept, T0) && strstr(kept, E0[1 + turn]) && !strstr(kept, "~~"));
    snprintf(x, sizeof x, "\"watched\":\"%.80s", E0[1]);
    assert(strstr(kept, x));
    cJSON_Delete(lib);
    lib = cJSON_Parse(kept);
    free(kept);
    for (int i = 0; i < 33000; i++) {
      snprintf(x, sizeof x, "gone:%070d", i);
      addon_id_short(x, y, sizeof y);
    }
    if (!turn && nt >= 64)
      assert(addon_id_lost(it.id));
    for (int i = 0; i < 41; i++) {
      snprintf(x, sizeof x, "tt%07d", 100 + i);
      load_meta(x, "");
    }
    lib_invalidate();
    ItemList l = { 0 };
    if (!turn) { /* its list is not in memory: asked for by the real id, then the next episode is there */
      pendCb = NULL;
      assert(!lib_cw_items_k(&l, LIB_CW_ALL) && pendCb);
      assert(nt < 64 || (pendUrl && strstr(pendUrl, T0 + 4)));
      free(l.items);
      pendCb(404, (const unsigned char *)"", 0, pendUd);
      long_load();
    }
    assert(lib_cw_items_k(&l, LIB_CW_ALL) == 1);
    assert(!strcmp(l.items[0].id, it.id));
    if (nt >= 64)
      is_whole(l.items[0].id, T0);
    if (ne >= 80)
      is_whole(l.items[0].videoId, E0[2]);
    else
      assert(!strcmp(l.items[0].videoId, E0[2]));
    if (!turn) {
      assert(l.items[0].up && l.items[0].upSe == 1 && l.items[0].upEp == 2);
      lib_set_progress(l.items[0].id, &l.items[0], l.items[0].videoId, 400, 1000, 1);
    } else {
      CwInfo ci;
      assert(!l.items[0].up && lib_cw_info(&l.items[0], &ci) && !strcmp(ci.vid, l.items[0].videoId));
      long_load();
      int f[3];
      lib_ep_watched_map(lib_get(T0), cJSON_GetObjectItem(sb_meta_cached("series", T0), "videos"), f);
      assert(f[0] && !f[1] && !f[2]);
      /* taken out of the row, and back when it plays again */
      assert(lib_cw_remove(l.items[0].id) && cJSON_GetObjectItem(dismissed, T0));
      ItemList m = { 0 };
      assert(!lib_cw_items_k(&m, LIB_CW_ALL));
      free(m.items);
      lib_set_progress(l.items[0].id, &l.items[0], l.items[0].videoId, 500, 1000, 1);
      assert(!cJSON_GetObjectItem(dismissed, T0));
    }
    free(l.items);
  }
  /* a stand-in nobody knows any more is kept nowhere */
  Item lost = { .id = "cnc:VGFtaWxVbHRyYVByb3ZpZGVyOjpodHRwczovL3R2~~0123456789abcdef",
                .type = "movie",
                .name = "Lost" };
  lib_toggle(&lost);
  lib_toggle_watched(&lost, NULL);
  lib_set_progress(lost.id, &lost, lost.id, 400, 1000, 1);
  assert(cJSON_GetArraySize(lib) == 1);
  cJSON_Delete(lib);
  cJSON_Delete(dismissed);
  lib = dismissed = NULL;
}
/* so many long ids that the first series' are forgotten: its list is asked for again, not used without them, and
   nothing is marked from it meanwhile (the marks before would be lost at the account) */
static void load_long(const char *sid, int eps) {
  char *b = malloc((size_t)eps * 3200 + 200), *p = b;
  p += sprintf(p, "{\"meta\":{\"id\":\"%s\",\"type\":\"series\",\"name\":\"S\",\"videos\":[", sid);
  for (int i = 1; i <= eps; i++)
    p += sprintf(p, "%s{\"id\":\"%s:%03000d\",\"season\":1,\"episode\":%d,\"released\":\"2020-01-01T00:00:00.000Z\"}",
                 i > 1 ? "," : "", sid, i, i);
  strcpy(p, "]}}");
  pendCb = NULL;
  sb_meta("series", sid, meta_cb, NULL);
  assert(pendCb);
  pendCb(200, (const unsigned char *)b, strlen(b), pendUd);
  free(b);
}
static const char *marks_of(const cJSON *l) {
  return cJSON_GetObjectItem(cJSON_GetObjectItem(l, "state"), "watched")->valuestring;
}
static void forgotten(void) {
  enum { EPS = 300 };
  Item it = { .id = "tt7000", .type = "series", .name = "S" };
  int f[EPS], n = 0;
  lib = cJSON_CreateObject();
  dismissed = cJSON_CreateObject();
  load_long(it.id, EPS);
  const cJSON *vs = cJSON_GetObjectItem(sb_meta_cached("series", it.id), "videos");
  const char *id[150];
  for (int i = 0; i < 150; i++)
    id[i] = cJSON_GetObjectItem(cJSON_GetArrayItem(vs, i), "id")->valuestring;
  cJSON *l = lib_new_item(&it);
  lib_set_eps_watched(l, vs, id, 150, 1);
  for (int i = 0; i < 9; i++) {
    char s[16];
    snprintf(s, sizeof s, "tt700%d", i + 1);
    load_long(s, EPS);
  }
  assert(addon_id_lost(id[0]) && !sb_meta_cached("series", it.id) && sb_meta_cached("series", "tt7009"));
  char *before = strdup(marks_of(l));
  id[0] = cJSON_GetObjectItem(cJSON_GetArrayItem(vs, EPS - 1), "id")->valuestring;
  lib_set_eps_watched(l, vs, id, 1, 1);
  assert(*before && !strcmp(before, marks_of(l)));
  free(before);
  load_long(it.id, EPS);
  vs = cJSON_GetObjectItem(sb_meta_cached("series", it.id), "videos");
  id[0] = cJSON_GetObjectItem(cJSON_GetArrayItem(vs, 249), "id")->valuestring;
  lib_set_eps_watched(l, vs, id, 1, 1);
  lib_ep_watched_map(l, vs, f);
  for (int i = 0; i < EPS; i++)
    n += f[i];
  assert(n == 151);
  cJSON_Delete(lib);
  cJSON_Delete(dismissed);
  lib = dismissed = NULL;
}
/* a channel whose id is a whole address, with a place another app of the account kept (its video is the channel
   itself): it plays from Continue Watching as from its row, stays out when taken out, and what is kept has the real id
 */
static void long_channel(void) {
  static const char ID[] =
      "cnc:VGFtaWxVbHRyYVByb3ZpZGVyOjpodHRwczovL3R2LmV4YW1wbGUubmV0L2NoYW5uZWxzL29uZS9pbmRleC5tM3U4";
  char b[700];
  snprintf(
      b, sizeof b,
      "{\"_id\":\"%s\",\"type\":\"tv\",\"name\":\"One\",\"removed\":false,\"temp\":false,\"state\":{\"video_id\":\"%s\","
      "\"timeOffset\":400,\"duration\":1000,\"lastWatched\":\"2026-01-01T00:00:00Z\"}}",
      ID, ID);
  lib = cJSON_CreateObject();
  dismissed = cJSON_CreateObject();
  cJSON_AddItemToObject(lib, ID, cJSON_Parse(b));
  lib_invalidate();
  ItemList l = { 0 };
  assert(lib_cw_items_k(&l, LIB_CW_ALL) == 1);
  Item card = l.items[0];
  free(l.items);
  CwInfo ci;
  assert(strcmp(card.id, ID) && !strcmp(card.videoId, card.id));
  assert(lib_cw_info(&card, &ci) && !strcmp(ci.vid, card.id));
  assert(lib_cw_remove(card.id) && cJSON_GetObjectItem(dismissed, ID));
  assert(!lib_cw_items_k(&l, LIB_CW_ALL));
  free(l.items);
  lib_set_progress(card.id, &card, card.videoId, 500, 1000, 1);
  const cJSON *st = cJSON_GetObjectItem(cJSON_GetObjectItem(lib, ID), "state");
  assert(!strcmp(cJSON_GetObjectItem(st, "video_id")->valuestring, ID) && !cJSON_GetObjectItem(dismissed, ID));
  /* a stand-in whose id was pushed out by many others is kept nowhere */
  Item lost = { .id = "cnc:VGFtaWxVbHRyYVByb3ZpZGVyOjpodHRwczovL3R2~~0123456789abcdef", .type = "tv", .name = "Lost" };
  assert(!lib_new_item(&lost) && !lib_toggle(&lost));
  lib_toggle_watched(&lost, NULL);
  lib_set_progress(lost.id, &lost, lost.id, 400, 1000, 1);
  assert(cJSON_GetArraySize(lib) == 1);
  /* a video's own id, longer than a card's: the card and its video have the one stand-in, which knows the whole id */
  static const char VID[] = "YouTube:a-video-with-an-id-of-its-own-that-is-a-little-longer-than-a-card-s";
  assert(strlen(VID) > 63 && strlen(VID) < sizeof card.videoId);
  cJSON *v = cJSON_Duplicate(cJSON_GetObjectItem(lib, ID), 1);
  cJSON_ReplaceItemInObject(v, "_id", cJSON_CreateString(VID));
  cJSON_ReplaceItemInObject(v, "type", cJSON_CreateString("YouTube"));
  cJSON_ReplaceItemInObject(cJSON_GetObjectItem(v, "state"), "video_id", cJSON_CreateString(VID));
  cJSON_DeleteItemFromObject(lib, ID);
  cJSON_AddItemToObject(lib, VID, v);
  lib_invalidate();
  assert(lib_cw_items_k(&l, LIB_CW_ALL) == 1 && !strcmp(l.items[0].videoId, l.items[0].id));
  char *whole = addon_id_full(l.items[0].videoId);
  assert(whole && !strcmp(whole, VID));
  free(whole);
  free(l.items);
  cJSON_Delete(lib);
  cJSON_Delete(dismissed);
  lib = dismissed = NULL;
}
int main(void) {
  long_channel();
  addons = cJSON_Parse("[{\"transportUrl\":\"https://bridge.test/manifest.json\",\"manifest\":{\"id\":\"bridge\","
                       "\"resources\":[\"meta\"],\"types\":[\"series\"],\"idPrefixes\":[\"cnc:\"]}}]");
  long_ids(3000, 3000);
  long_ids(70, 90);
  long_ids(30, 75);
  long_ids(100, 3000);
  forgotten();
  cJSON_Delete(addons);
  addons = NULL;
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
  upcoming();
  puts("library watched badge passed");
  return 0;
}

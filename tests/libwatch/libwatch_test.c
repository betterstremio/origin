/* The watched badge of a series whose episode list left memory: the kept answer is asked for every card in every
   frame, so it must not read the library again until the store moves or its next episode airs. And Continue Watching:
   the series whose next episode is not out yet, after what can be played, until it airs. */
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

static cJSON *looked; /* the finished series looked at, by id */
static cJSON *lib, *dismissed, *addons; /* addons: NULL, the default one, which knows "tt" ids only */
static const char *cwUpcoming;
static int cwStale;
static unsigned serial = 1;
static int libReads;
static NetCb pendCb;
static void *pendUd;
static struct {
  NetCb cb;
  void *ud;
} askedNet[64]; /* the requests not answered yet */
static int nAsked;
cJSON *store_branch(const char *key, int create) {
  (void)create;
  if (!strcmp(key, "lib")) {
    libReads++;
    return lib;
  }
  return !strcmp(key, "cwDismissed") ? dismissed : NULL;
}
cJSON *store_node(const char *key) {
  return !strcmp(key, "lib")           ? lib
         : !strcmp(key, "cwDismissed") ? dismissed
         : !strcmp(key, "addons")      ? addons
         : !strcmp(key, "cwLooked")    ? looked
                                       : NULL;
}
int store_set_node(const char *key, cJSON *n) {
  if (!strcmp(key, "cwLooked") && n != looked) {
    cJSON_Delete(looked);
    looked = n;
  }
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
  (void)url;
  pendCb = cb;
  pendUd = ud;
  if (nAsked < 64) {
    askedNet[nAsked].cb = cb;
    askedNet[nAsked++].ud = ud;
  }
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
static void load_meta_of(const char *type, const char *id, const char *videos) {
  char body[2048];
  snprintf(body, sizeof body,
           "{\"meta\":{\"id\":\"%s\",\"type\":\"%s\",\"name\":\"Name of %s\",\"status\":\"Continuing\","
           "\"videos\":[%s]}}",
           id, type, id, videos);
  pendCb = NULL;
  sb_meta(type, id, meta_cb, NULL);
  assert(pendCb);
  nAsked--;
  pendCb(200, (const unsigned char *)body, strlen(body), pendUd);
}
static void answer_none(void) { /* no addon knows any of them */
  int n = nAsked;
  nAsked = 0;
  for (int i = 0; i < n; i++)
    askedNet[i].cb(404, (const unsigned char *)"", 0, askedNet[i].ud);
}
static void load_meta(const char *id, const char *videos) {
  load_meta_of("series", id, videos);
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
  cJSON_Delete(lib);
  cJSON_Delete(dismissed);
  lib = dismissed = NULL;
}
/* one episode marked by hand, whatever its id looks like, for a title the library does not have yet */
static void mark_one(const char *type, const char *id, const char *vid, const char *next) {
  Item it = { 0 };
  snprintf(it.id, sizeof it.id, "%s", id);
  snprintf(it.type, sizeof it.type, "%s", type);
  snprintf(it.videoId, sizeof it.videoId, "%s", vid);
  char list[512];
  snprintf(list, sizeof list,
           "{\"id\":\"%s\",\"season\":1,\"episode\":4,\"released\":\"2020-01-01T00:00:00.000Z\"},"
           "{\"id\":\"%s\",\"season\":1,\"episode\":5,\"released\":\"2020-01-08T00:00:00.000Z\"}",
           vid, next);
  const cJSON *none = NULL;
  lib_toggle_watched(&it, none); /* the list did not come: nothing is made up */
  assert(!cJSON_GetObjectItem(lib, id));
  load_meta_of(type, id, list);
  const cJSON *videos = cJSON_GetObjectItem(sb_meta_cached(type, id), "videos");
  assert(lib_item_is_ep(&it) && !lib_is_marked_watched(&it));
  lib_toggle_watched(&it, videos);
  cJSON *l = cJSON_GetObjectItem(lib, id), *s = cJSON_GetObjectItem(l, "state");
  assert(lib_is_marked_watched(&it) && !lib_movie_watched(l));
  assert(!strncmp(cJSON_GetObjectItem(l, "name")->valuestring, "Name of ", 8));
  snprintf(it.videoId, sizeof it.videoId, "%s", next);
  assert(!lib_is_marked_watched(&it));
  /* a series: Continue Watching goes on with the next one */
  ItemList row = { 0 };
  lib_cw_items_k(&row, LIB_CW_ALL);
  assert(row.n == !strcmp(type, "series") && (!row.n || !strcmp(row.items[0].videoId, next)));
  free(row.items);
  /* and back: the title itself was never touched */
  snprintf(it.videoId, sizeof it.videoId, "%s", vid);
  lib_toggle_watched(&it, videos);
  assert(!lib_is_marked_watched(&it) && !sb_watched_bits_any(cJSON_GetObjectItem(s, "watched")->valuestring));
  assert(cJSON_GetObjectItem(s, "timesWatched")->valuedouble == 0);
  cJSON_DeleteItemFromObject(lib, id);
  lib_invalidate();
}
static void marks(void) {
  lib = cJSON_CreateObject();
  addons =
      cJSON_Parse("[{\"transportUrl\":\"http://a/manifest.json\",\"manifest\":{\"id\":\"a\",\"resources\":[\"meta\"],"
                  "\"types\":[\"series\",\"anime\",\"movie\"]}}]");
  lib_invalidate();
  mark_one("series", "tt5", "tt5:1:4", "tt5:1:5");
  mark_one("series", "plain", "vid4", "vid5");
  mark_one("series", "kitsu:123", "kitsu:123:4", "kitsu:123:5");
  mark_one("anime", "kitsu:124", "kitsu:124:4", "kitsu:124:5");
  /* the title itself: a film, also one whose video has an id of its own, or that comes as an anime of one video */
  Item film = { .id = "tt6", .type = "movie", .videoId = "tt6" },
       own = { .id = "f:1", .type = "movie", .videoId = "x:1:1" },
       one = { .id = "kitsu:9", .type = "anime", .videoId = "kitsu:9:1" }, card = { .id = "tt5", .type = "series" };
  load_meta_of("anime", "kitsu:9", "{\"id\":\"kitsu:9:1\"}");
  assert(!lib_item_is_ep(&film) && !lib_item_is_ep(&own) && !lib_item_is_ep(&one) && !lib_item_is_ep(&card));
  lib_toggle_watched(&own, NULL);
  assert(lib_is_marked_watched(&own) && lib_movie_watched(cJSON_GetObjectItem(lib, "f:1")));
  cJSON_Delete(lib);
  cJSON_Delete(addons);
  lib = addons = NULL;
}
/* a place past 95 % is not "being watched" (it was up to 96 %) */
static void at_the_end(void) {
  lib = cJSON_Parse("{\"ttm\":{\"_id\":\"ttm\",\"type\":\"movie\",\"name\":\"Film\",\"state\":{\"timeOffset\":955,"
                    "\"duration\":1000,\"video_id\":\"ttm\"}}}");
  lib_invalidate();
  ItemList row = { 0 };
  assert(lib_cw_items_k(&row, LIB_CW_ALL) == 0);
  free(row.items);
  cJSON_SetNumberValue(cJSON_GetObjectItem(cJSON_GetObjectItem(cJSON_GetObjectItem(lib, "ttm"), "state"), "timeOffset"),
                       940);
  lib_invalidate();
  assert(lib_cw_items_k(&row, LIB_CW_ALL) == 1);
  free(row.items);
  cJSON_Delete(lib);
  lib = NULL;
}
/* a series all watched long ago: out of the row, until it goes on */
static void back(void) {
  const long day = 86400;
  time_t now = time(NULL);
  lib = cJSON_CreateObject();
  dismissed = cJSON_CreateObject();
  cw_series("ttnew", 400 * day, now - 5 * day); /* a new season since */
  cw_series("ttleft", 400 * day, now - 500 * day); /* left in the middle: the next one was out already */
  cw_series("ttlong", 400 * day, now - 200 * day); /* it went on, but not lately */
  cw_series("ttsoon", 300 * day, now + 3 * day); /* about to go on */
  cw_series("ttfar", 300 * day, now + 60 * day);
  cw_series("ttage", 3000 * day, now - 5 * day);
  cw_series("tthere", 10 * day, now - 9 * day);
  cw_series("ttthis", 2 * day, now - 9 * day);
  lib_invalidate();
  assert(!strcmp(cw_row(LIB_CW_ALL | LIB_CW_UPCOMING), "ttthis ttnew tthere [ttsoon]"));
  assert(!strcmp(cw_row(LIB_CW_ALL), "ttthis ttnew tthere "));
  /* those that did not go on are not looked at again for some days; the others are not noted */
  assert(cJSON_GetArraySize(looked) == 3 && cJSON_GetObjectItem(looked, "ttleft") &&
         cJSON_GetObjectItem(looked, "ttlong") && cJSON_GetObjectItem(looked, "ttfar"));
  for (int i = 200; i < 242; i++) { /* (its list out of memory, to read another) */
    char id[16];
    snprintf(id, sizeof id, "tt%07d", i);
    load_meta(id, "");
  }
  cw_series("ttleft", 400 * day, now - 4 * day);
  cw_series("ttnew", 400 * day, now - 5 * day);
  cw_series("tthere", 10 * day, now - 9 * day);
  cw_series("ttthis", 2 * day, now - 9 * day);
  lib_invalidate();
  assert(!strcmp(cw_row(LIB_CW_ALL), "ttthis ttnew tthere "));
  cJSON_SetNumberValue(cJSON_GetObjectItem(looked, "ttleft"), (double)(now - 4 * day));
  assert(!strcmp(cw_row(LIB_CW_ALL), "ttthis ttleft ttnew tthere "));
  /* taken out of the row, it stays out */
  assert(lib_cw_remove("ttnew"));
  assert(!strcmp(cw_row(LIB_CW_ALL), "ttthis ttleft tthere "));
  /* a library full of old series whose lists are not in memory: a few of them are asked for, two at a time. One no
     addon knows makes room for the next */
  cJSON_Delete(lib);
  lib = cJSON_CreateObject();
  cJSON_Delete(looked);
  looked = NULL;
  for (int i = 0; i < 60; i++) {
    char id[16];
    snprintf(id, sizeof id, "tt9%06d", i);
    cw_series(id, (100 + i) * day, now - 500 * day);
  }
  for (int i = 300; i < 342; i++) {
    char id[16];
    snprintf(id, sizeof id, "tt%07d", i);
    load_meta(id, "");
  }
  answer_none();
  int asks = 0;
  for (int k = 0; k < 100; k++) {
    lib_invalidate();
    cw_row(LIB_CW_ALL);
    assert(nAsked <= 2);
    asks += nAsked;
    answer_none();
  }
  assert(asks > 15 && asks <= 24 && !looked); /* (some were looked at above; without an answer nothing is noted) */
  /* another profile with other addons: they are asked at once, and theirs is the answer that counts */
  sb_meta_addons_changed();
  lib_invalidate();
  cw_row(LIB_CW_ALL);
  assert(nAsked == 2 && !looked);
  answer_none();
  cJSON_Delete(lib);
  cJSON_Delete(dismissed);
  cJSON_Delete(looked);
  lib = dismissed = looked = NULL;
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
  /* a video's own id, longer than a card's and not than a video's, stays whole */
  static const char VID[] = "YouTube:a-video-with-an-id-of-its-own-that-is-a-little-longer-than-a-card-s";
  assert(strlen(VID) > 63 && strlen(VID) < sizeof card.videoId);
  cJSON *v = cJSON_Duplicate(cJSON_GetObjectItem(lib, ID), 1);
  cJSON_ReplaceItemInObject(v, "_id", cJSON_CreateString(VID));
  cJSON_ReplaceItemInObject(v, "type", cJSON_CreateString("YouTube"));
  cJSON_ReplaceItemInObject(cJSON_GetObjectItem(v, "state"), "video_id", cJSON_CreateString(VID));
  cJSON_DeleteItemFromObject(lib, ID);
  cJSON_AddItemToObject(lib, VID, v);
  lib_invalidate();
  assert(lib_cw_items_k(&l, LIB_CW_ALL) == 1 && !strcmp(l.items[0].videoId, VID));
  free(l.items);
  cJSON_Delete(lib);
  cJSON_Delete(dismissed);
  lib = dismissed = NULL;
}
int main(void) {
  long_channel();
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
  marks();
  at_the_end();
  back();
  puts("library watched badge passed");
  return 0;
}

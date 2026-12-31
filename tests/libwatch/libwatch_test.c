/* The watched badge of a series whose episode list left memory: the kept answer is asked for every card in every
   frame, so it must not read the library again until the store moves or its next episode airs. And Continue Watching:
   the series whose next episode is not out yet, after what can be played, until it airs; and a long history, whose
   episode lists are asked for in turn without the row being built for each. */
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
#include <SDL2/SDL_timer.h>

static cJSON *lib, *dismissed;
static const char *cwUpcoming;
static int cwStale;
static unsigned serial = 1;
static int libReads;
static NetCb pendCb;
static void *pendUd;
static double nowS;
static Uint32 ticks = 1000;
Uint32 SDL_GetTicks(void) {
  return ticks;
}
cJSON *store_branch(const char *key, int create) {
  (void)create;
  if (!strcmp(key, "lib")) {
    libReads++;
    return lib;
  }
  return !strcmp(key, "cwDismissed") ? dismissed : NULL;
}
cJSON *store_node(const char *key) {
  return !strcmp(key, "lib") ? lib : !strcmp(key, "cwDismissed") ? dismissed : NULL;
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
/* the app's clock (run.sh: -Dtime=t_time), moved forward by a test */
static time_t shift;
time_t t_time(time_t *out) {
  struct timespec ts;
  clock_gettime(CLOCK_REALTIME, &ts);
  if (out)
    *out = ts.tv_sec + shift;
  return ts.tv_sec + shift;
}
double app_now(void) {
  return nowS;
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
unsigned char *cache_read(const char *key, long maxAge, size_t *n) {
  (void)key;
  (void)maxAge;
  (void)n;
  return NULL;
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
/* what Up next asked for, in order */
static struct {
  char id[16];
  NetCb cb;
  void *ud;
} lined[80];
static int nLined, nAnswered;
unsigned net_get_bg_max(const char *url, int timeoutMs, size_t maxBody, NetCb cb, void *ud) {
  (void)timeoutMs;
  (void)maxBody;
  net_get(url, cb, ud);
  if (nLined < 80) {
    snprintf(lined[nLined].id, sizeof lined[0].id, "%.9s", strrchr(url, '/') + 1);
    lined[nLined].cb = cb;
    lined[nLined++].ud = ud;
  }
  return 1;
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

/* a download seen without a network: its show's list of episodes may be nowhere, and the mark is kept all the same */
static void one_episode(void) {
  const char *text = "{\"id\":\"tt8:1:1\",\"season\":1,\"episode\":1,\"released\":\"2020-01-01T00:00:00.000Z\"},"
                     "{\"id\":\"tt8:1:2\",\"season\":1,\"episode\":2,\"released\":\"2020-01-08T00:00:00.000Z\"},"
                     "{\"id\":\"tt8:1:3\",\"season\":1,\"episode\":3,\"released\":\"2020-01-15T00:00:00.000Z\"}";
  char b[1024];
  snprintf(b, sizeof b, "[%s]", text);
  cJSON *videos = cJSON_Parse(b);
  int f[3] = { 1, 0, 0 };
  char *bits = sb_watched_bits(videos, f);
  cJSON *l =
      cJSON_Parse("{\"_id\":\"tt8\",\"type\":\"series\",\"state\":{\"video_id\":\"tt8:1:2\",\"timeOffset\":9000}}");
  cJSON *s = cJSON_GetObjectItem(l, "state");
  cJSON_AddStringToObject(s, "watched", bits);
  free(bits);
  assert(lib_watched_at(l) == 0);
  lib_set_ep_watched(l, "tt8:1:2", 1, 2);
  lib_set_ep_watched(l, "tt8:1:2", 1, 2);
  assert(cJSON_GetArraySize(cJSON_GetObjectItem(s, "watchedEpisodes")) == 1);
  assert(cJSON_GetObjectItem(s, "timeOffset")->valuedouble == 0);
  assert(time(NULL) * 1000.0 - lib_watched_at(l) < 5000);
  lib_ep_watched_map(l, videos, f);
  assert(f[0] && f[1] && !f[2]); /* beside what the account had */
  /* with the list at hand it goes where the other apps read it, and takes the noted one along */
  load_meta("tt8", text);
  lib_set_ep_watched(l, "tt8:1:3", 1, 3);
  assert(!cJSON_GetObjectItem(s, "watchedEpisodes"));
  memset(f, 0, sizeof f);
  lib_ep_watched_map(l, videos, f);
  assert(f[0] && f[1] && f[2]);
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
  /* one from another app, left on an episode (or of a title) whose id does not fit: it cannot go on from here */
  char b[600];
  for (int i = 0; i < 2; i++) {
    snprintf(
        b, sizeof b,
        "{\"_id\":\"%0*d\",\"type\":\"series\",\"name\":\"Long\",\"state\":{\"timeOffset\":100000,\"duration\":1000000,"
        "\"video_id\":\"%0*d\"}}",
        i ? 9 : 64, 1, i ? 80 : 9, 2);
    cJSON_AddItemToObject(lib, i ? "long episode" : "long title", cJSON_Parse(b));
  }
  lib_invalidate();
  assert(!strcmp(cw_row(LIB_CW_ALL | LIB_CW_UPCOMING), "ttb ttc "));
  /* a channel's long id is no reason to leave it out: it has a stand-in */
  snprintf(b, sizeof b, "{\"_id\":\"%064d\",\"type\":\"tv\"}", 1);
  cJSON *ch = cJSON_Parse(b);
  assert(lib_fits(ch));
  cJSON_ReplaceItemInObject(ch, "type", cJSON_CreateString("movie"));
  assert(!lib_fits(ch));
  cJSON_Delete(ch);
  /* ... until it is put back */
  assert(!lib_cw_put_back("ttb", 0) && lib_cw_put_back("tta", 1));
  assert(!strcmp(cw_row(LIB_CW_ALL | LIB_CW_UPCOMING), "ttb ttc "));
  assert(lib_cw_put_back("tta", 0) && !lib_cw_put_back("tta", 1) && !lib_cw_put_back("none", 0));
  assert(strstr(cw_row(LIB_CW_ALL | LIB_CW_UPCOMING), "[tta]"));
  cJSON_Delete(lib);
  cJSON_Delete(dismissed);
  lib = dismissed = NULL;
}
/* 60 series finished lately, none of their lists in memory (which holds 40) */
static void long_history(void) {
  enum { N = 60 };
  char b[1024], id[16], seen[40];
  lib = cJSON_CreateObject();
  for (int i = 0; i < N; i++) {
    time_t t = time(NULL) - 100 * (i + 1);
    strftime(seen, sizeof seen, "%Y-%m-%dT%H:%M:%S.000Z", gmtime(&t));
    snprintf(id, sizeof id, "tt%07d", 5000 + i);
    snprintf(b, sizeof b,
             "{\"_id\":\"%s\",\"type\":\"series\",\"name\":\"%s\",\"state\":{\"lastWatched\":\"%s\",\"timeOffset\":0,"
             "\"duration\":1000,\"video_id\":\"%s:1:1\",\"watchedEpisodes\":[\"%s:1:1\"]}}",
             id, id, seen, id, id);
    cJSON_AddItemToObject(lib, id, cJSON_Parse(b));
  }
  lib_invalidate();
  ItemList l = { 0 };
  nLined = cwStale = 0;
  assert(lib_cw_items_k(&l, LIB_CW_ALL) == 0 && nLined == 2 && !cwStale);
  free(l.items);
  while (nAnswered < nLined) {
    const char *s = lined[nAnswered].id;
    snprintf(id, sizeof id, "tt%07d", 5000 + nAnswered);
    assert(!strcmp(s, id)); /* the one watched last first, each once */
    snprintf(b, sizeof b,
             "{\"meta\":{\"id\":\"%s\",\"type\":\"series\",\"videos\":[{\"id\":\"%s:1:1\",\"season\":1,\"episode\":1,"
             "\"released\":\"2020-01-01T00:00:00.000Z\"},{\"id\":\"%s:1:2\",\"season\":1,\"episode\":2,\"released\":"
             "\"2020-01-08T00:00:00.000Z\"}]}}",
             s, s, s);
    int none = nAnswered == 7; /* (its addon has no list of it) */
    if (nAnswered == 30)
      ticks += 300;
    lined[nAnswered].cb(none ? 404 : 200, (const unsigned char *)b, none ? 0 : strlen(b), lined[nAnswered].ud);
    nAnswered++;
    assert(nLined - nAnswered == (N - nAnswered < 2 ? N - nAnswered : 2)); /* two at a time, without a build between */
    /* the row is told at the first answer, 300 ms on, and at the end */
    assert(cwStale == 1 + (nAnswered > 30) + (nAnswered == N));
  }
  assert(nLined == N);
  assert(lib_cw_items_k(&l, LIB_CW_ALL) == N - 1 && nLined == N && cwStale == 3);
  for (int i = 0; i < l.n; i++) {
    snprintf(id, sizeof id, "tt%07d", 5000 + i + (i >= 7));
    assert(!strcmp(l.items[i].id, id) && l.items[i].upEp == 2);
  }
  free(l.items);
  cJSON_Delete(lib);
  lib = NULL;
}
/* the network comes after the app: a series whose list nobody answered is asked for again soon, and the row is built
   again for it; one that an addon has no list of is not */
static void late_network(void) {
  lib = cJSON_CreateObject();
  dismissed = cJSON_CreateObject();
  cw_series("ttn", 100, time(NULL) - 86400);
  for (int i = 200; i < 242; i++) { /* (its list out of memory) */
    char id[16];
    snprintf(id, sizeof id, "tt%07d", i);
    load_meta(id, "");
  }
  lib_invalidate();
  static const int wait[] = { 30, 60, 120, 240, 480, 600, 600 };
  for (int i = 0; i < 7; i++) {
    pendCb = NULL;
    assert(!strcmp(cw_row(LIB_CW_ALL), "") && pendCb);
    pendCb(i == 1 ? 503 : 0, NULL, 0, pendUd);
    pendCb = NULL;
    cwStale = 0;
    shift += wait[i] - 2;
    lib_cw_tick();
    assert(!cwStale && !strcmp(cw_row(LIB_CW_ALL), "") && !pendCb);
    shift += 3;
    lib_cw_tick();
    assert(cwStale == 1);
  }
  assert(!strcmp(cw_row(LIB_CW_ALL), "") && pendCb);
  static const char none[] = "{\"meta\":{}}";
  pendCb(200, (const unsigned char *)none, sizeof none - 1, pendUd);
  pendCb = NULL;
  cwStale = 0;
  shift += 590;
  lib_cw_tick();
  assert(!cwStale && !strcmp(cw_row(LIB_CW_ALL), "") && !pendCb);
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
  const cJSON *l = cJSON_GetObjectItem(lib, "tt0000001");
  assert(lib_series_known(l)); /* and My List does not ask for its list again, for six hours */
  nowS = 6 * 3600 + 1;
  assert(!lib_series_known(l));
  nowS = 0;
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
  assert(caught() == 0 && !lib_series_known(l));
  /* kept again, then its next episode airs: the kept answer no longer holds */
  cJSON_AddItemToArray(cJSON_GetObjectItem(st, "watchedEpisodes"), cJSON_CreateString("tt0000001:1:2"));
  serial++;
  unsigned before = sb_meta_version();
  const char *came[40];
  load_meta("tt0000001", videos);
  assert(sb_meta_newer(before, "series", came, 40) == 1 && !strcmp(came[0], "tt0000001"));
  assert(!sb_meta_newer(before, "movie", came, 40) && !sb_meta_newer(sb_meta_version(), "series", came, 40));
  assert(caught() == 1);
  for (int i = 2; i < 42; i++) {
    char id[16];
    snprintf(id, sizeof id, "tt%07d", i);
    load_meta(id, "");
  }
  assert(caught() == 1);
  while (time(NULL) <= at)
    sleep(1);
  assert(caught() == 0 && !lib_series_known(l));
  cJSON *none = cJSON_Parse("{\"_id\":\"tt0000077\",\"state\":{\"watched\":\"\"}}");
  assert(lib_series_known(none)); /* no episode seen: no list says otherwise */
  cJSON_Delete(none);
  cJSON_Delete(lib);
  lib = NULL;
  long_series();
  one_episode();
  late_network();
  long_history();
  upcoming(); /* (leaves an ask without its answer) */
  puts("library watched badge passed");
  return 0;
}

/* A Stremio account's library coming down and going up (sb_pull_library), against a made-up server that answers when
   the test says so: a large library, a title changed while an answer is on its way, a sign-out in the middle, a device
   clock that is behind, times with a fraction. */
#include "core/net.h"
#include "core/stremio.h"
#include "core/upnext.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <SDL2/SDL_timer.h>

/* ---- the store: one tree ------------------------------------------------------------------------------------ */
static cJSON *root;
static unsigned serial = 1;
static int flushes, saves, lazies; /* writes asked for: at once, a moment later, within a minute */
cJSON *store_node(const char *key) {
  return cJSON_GetObjectItemCaseSensitive(root, key);
}
int store_set_node(const char *key, cJSON *n) {
  cJSON *cur = store_node(key);
  if (cur != n) {
    cJSON_DeleteItemFromObjectCaseSensitive(root, key);
    cJSON_AddItemToObject(root, key, n);
  } else
    saves++;
  serial++;
  return 1;
}
cJSON *store_branch(const char *key, int array) {
  cJSON *n = store_node(key);
  if (!n) {
    n = array ? cJSON_CreateArray() : cJSON_CreateObject();
    store_set_node(key, n);
  }
  return n;
}
void store_remove(const char *key) {
  cJSON_DeleteItemFromObjectCaseSensitive(root, key);
  serial++;
}
const char *store_get(const char *key, const char *fallback) {
  const cJSON *n = store_node(key);
  return cJSON_IsString(n) ? n->valuestring : fallback;
}
void store_set(const char *key, const char *v) {
  store_set_node(key, cJSON_CreateString(v));
}
unsigned store_serial(void) {
  return serial;
}
void store_touch_lazy(void) {
  lazies++;
  serial++;
}
void store_flush(void) {
  flushes++;
}
int store_sign_out(void) {
  return 1;
}
void store_scope_forget(const char *prefix) {
  (void)prefix;
}
/* ---- the rest of the app, as far as the library asks it ------------------------------------------------------ */
int sp_local_only(void) {
  return 0;
}
void sp_forget(void) {}
int device_kids_active(void) {
  return 0;
}
static int away;
int app_away(void) {
  return away;
}
int iptv_is_id(const char *id) {
  return id && !strncmp(id, "iptv:", 5);
}
int iptv_allowed(const char *channelId) {
  (void)channelId;
  return 1;
}
unsigned iptv_meta_rev(void) {
  return 0;
}
Uint32 SDL_GetTicks(void) {
  static Uint32 t;
  return ++t;
}
const char *T(const char *en) {
  return en;
}
void nv_push_soon(void) {}
int nv_logout(void) {
  return 0;
}
unsigned nv_lib_sync_age(void) {
  return 0;
}
void nv_sync_addons(void (*cb)(int, void *), void *ud) {
  (void)cb;
  (void)ud;
}
void nv_sync_library(void (*cb)(int, void *), void *ud) {
  (void)cb;
  (void)ud;
}
cJSON *net_json(const unsigned char *body) {
  return cJSON_Parse((const char *)body);
}
void net_json_free(cJSON *j) {
  cJSON_Delete(j);
}
int cache_known(const char *key, long maxAge) {
  (void)key;
  (void)maxAge;
  return 0;
}
static cJSON *details; /* tt1's, as kept on the disk; NULL: not there */
unsigned char *cache_read(const char *key, long maxAge, size_t *n) {
  (void)maxAge;
  if (!details || strcmp(key, "meta:series_tt1"))
    return NULL;
  char *s = cJSON_PrintUnformatted(details);
  *n = strlen(s);
  return (unsigned char *)s;
}
/* ---- the account server: what was asked waits until server_answer ------------------------------------------- */
static cJSON *account; /* id: item */
static struct {
  char path[24];
  cJSON *body;
  NetCb cb;
  void *ud;
} asked[64];
static int nAsked, pages, refuse, writes;
unsigned net_post_json(const char *url, const char *json, NetCb cb, void *ud) {
  if (refuse)
    return 0;
  assert(nAsked < 64);
  snprintf(asked[nAsked].path, sizeof asked[0].path, "%s", strrchr(url, '/') + 1);
  asked[nAsked].body = cJSON_Parse(json);
  asked[nAsked].cb = cb;
  asked[nAsked++].ud = ud;
  return 1;
}
static cJSON *item(const char *id, const char *mtime, double offset) {
  char j[512];
  snprintf(j, sizeof j,
           "{\"_id\":\"%s\",\"name\":\"%s\",\"type\":\"movie\",\"removed\":false,\"temp\":false,"
           "\"_ctime\":\"2020-01-01T00:00:00.000Z\",\"_mtime\":\"%s\",\"state\":{\"timeOffset\":%.3f,"
           "\"duration\":6000000,\"video_id\":\"%s\"}}",
           id, id, mtime, offset, id);
  return cJSON_Parse(j);
}
static const char *addonList; /* the account's addons, as JSON (NULL: an answer without a list) */
static int answer(int status) { /* the oldest question; 0: none */
  if (!nAsked)
    return 0;
  char path[24];
  snprintf(path, sizeof path, "%s", asked[0].path);
  cJSON *body = asked[0].body, *res = cJSON_CreateArray(), *o = cJSON_CreateObject(), *it;
  NetCb cb = asked[0].cb;
  void *ud = asked[0].ud;
  memmove(asked, asked + 1, sizeof asked[0] * (size_t)--nAsked);
  if (!strcmp(path, "datastoreMeta"))
    cJSON_ArrayForEach(it, account) {
      cJSON *row = cJSON_CreateArray(), *m = cJSON_GetObjectItem(it, "_mtime");
      cJSON_AddItemToArray(row, cJSON_CreateString(it->string));
      cJSON_AddItemToArray(row, cJSON_Duplicate(m, 0));
      cJSON_AddItemToArray(res, row);
    }
  else if (!strcmp(path, "datastoreGet")) {
    pages++;
    cJSON_ArrayForEach(it, cJSON_GetObjectItem(body, "ids"))
      cJSON_AddItemToArray(res, cJSON_Duplicate(cJSON_GetObjectItem(account, it->valuestring), 1));
  } else if (!strcmp(path, "datastorePut") && status == 200 && ++writes)
    cJSON_ArrayForEach(it, cJSON_GetObjectItem(body, "changes")) {
      const char *id = cJSON_GetObjectItem(it, "_id")->valuestring;
      assert(!cJSON_GetObjectItem(it, "synced")); /* (this device's own note) */
      cJSON_DeleteItemFromObject(account, id);
      cJSON_AddItemToObject(account, id, cJSON_Duplicate(it, 1));
    }
  cJSON_Delete(body);
  if (!strcmp(path, "addonCollectionGet")) {
    cJSON_Delete(res);
    res = cJSON_CreateObject();
    if (addonList)
      cJSON_AddItemToObject(res, "addons", cJSON_Parse(addonList));
  }
  cJSON_AddItemToObject(o, "result", res);
  char *s = cJSON_PrintUnformatted(o);
  cJSON_Delete(o);
  if (cb)
    cb(status, (const unsigned char *)s, strlen(s), ud);
  free(s);
  return 1;
}
static char *late_get(void) { /* the oldest question's answer as the server writes it now, still on its way */
  assert(nAsked && !strcmp(asked[0].path, "datastoreGet"));
  cJSON *res = cJSON_CreateArray(), *it, *o = cJSON_CreateObject();
  cJSON_ArrayForEach(it, cJSON_GetObjectItem(asked[0].body, "ids"))
    cJSON_AddItemToArray(res, cJSON_Duplicate(cJSON_GetObjectItem(account, it->valuestring), 1));
  cJSON_AddItemToObject(o, "result", res);
  char *s = cJSON_PrintUnformatted(o);
  cJSON_Delete(o);
  return s;
}
static void answer_all(void) {
  while (answer(200))
    ;
}
static int told, toldChanged, toldAt;
static void on_told(int changed, void *ud) {
  (void)ud;
  told++;
  toldChanged = changed;
  toldAt = cJSON_GetArraySize(store_node("lib"));
}
static void iso(char *out, size_t cap, long ahead) {
  time_t t = time(NULL) + ahead;
  strftime(out, cap, "%Y-%m-%dT%H:%M:%S.000Z", gmtime(&t));
}
static void sign_in(void) {
  store_set("authKey", "key");
  cJSON_Delete(account);
  account = cJSON_CreateObject();
  told = pages = 0;
}
static double st(const cJSON *it, const char *k) {
  return cJSON_GetObjectItem(cJSON_GetObjectItem(it, "state"), k)->valuedouble;
}
static const char *str(const cJSON *it, const char *k) {
  return cJSON_GetObjectItem(it, k)->valuestring;
}

/* 5200 titles, the newest last in the server's list: all of them come, the newest 500 first, and the caller (the
   sign-in's loading) goes on after those */
static void test_large(void) {
  sign_in();
  for (int i = 0; i < 5200; i++) {
    char id[16], mt[32];
    snprintf(id, sizeof id, "tt%07d", i);
    snprintf(mt, sizeof mt, "2020-01-01T%02d:%02d:%02d.000Z", i / 3600, i / 60 % 60, i % 60);
    cJSON_AddItemToObject(account, id, item(id, mt, 0));
  }
  flushes = saves = lazies = 0;
  sb_pull_library(on_told, NULL);
  answer(200);
  answer(200);
  assert(lib_get("tt0005199") && !lib_get("tt0005000"));
  answer_all();
  assert(cJSON_GetArraySize(store_node("lib")) == 5200 && pages == 52);
  assert(told == 1 && toldChanged == 1 && toldAt == 500);
  /* the whole state is not written on this thread, and saved once: at the end */
  assert(!flushes && saves == 1 && lazies == 10);
  /* nothing new: nothing asked for */
  sb_pull_library(on_told, NULL);
  answer_all();
  assert(pages == 52 && told == 2 && !toldChanged && !flushes && saves == 1 && lazies == 10);
  /* a page that fails is left for the next sync, the others still come */
  for (int i = 0; i < 300; i++) {
    char id[16];
    snprintf(id, sizeof id, "tt%07d", 9000 + i);
    cJSON_AddItemToObject(account, id, item(id, "2021-01-01T00:00:00.000Z", 0));
  }
  sb_pull_library(on_told, NULL);
  answer(200);
  answer(500);
  answer_all();
  assert(cJSON_GetArraySize(store_node("lib")) == 5400);
  sb_pull_library(on_told, NULL);
  answer_all();
  assert(cJSON_GetArraySize(store_node("lib")) == 5500);
  sb_forget_local();
}
/* a film watched on another device, then on here while the sync's answer is on its way */
static void test_changed_meanwhile(void) {
  sign_in();
  char mt[32];
  iso(mt, sizeof mt, -3600);
  cJSON_AddItemToObject(store_branch("lib", 0), "tt1", item("tt1", "2020-01-01T00:00:00.000Z", 100));
  cJSON_AddItemToObject(account, "tt1", item("tt1", mt, 200));
  sb_pull_library(on_told, NULL);
  answer(200);
  Item it = { .id = "tt1", .type = "movie" };
  lib_set_progress("tt1", &it, "tt1", 300, 6000000, 1);
  answer_all();
  assert(st(lib_get("tt1"), "timeOffset") == 300 && st(cJSON_GetObjectItem(account, "tt1"), "timeOffset") == 300);
  sb_forget_local();
}
/* the same, but the change here reaches the account while a slow page is on its way, whose answer is from before it:
   the place just watched stays, and the next sync has nothing to put right */
static void test_late_page(void) {
  sign_in();
  char mt[32];
  iso(mt, sizeof mt, -3600);
  cJSON_AddItemToObject(account, "tt1", item("tt1", mt, 200));
  cJSON_AddItemToObject(account, "tt2", item("tt2", mt, 200));
  sb_pull_library(on_told, NULL);
  answer_all();
  iso(mt, sizeof mt, -1800); /* (another device went on with both) */
  cJSON_ReplaceItemInObject(account, "tt1", item("tt1", mt, 210));
  cJSON_ReplaceItemInObject(account, "tt2", item("tt2", mt, 210));
  sb_pull_library(on_told, NULL);
  answer(200);
  char *old = late_get();
  NetCb cb = asked[0].cb;
  void *ud = asked[0].ud;
  cJSON_Delete(asked[0].body);
  nAsked = 0;
  Item it = { .id = "tt1", .type = "movie" };
  lib_set_progress("tt1", &it, "tt1", 300, 6000000, 1);
  answer_all();
  assert(st(cJSON_GetObjectItem(account, "tt1"), "timeOffset") == 300 &&
         !cJSON_GetObjectItem(lib_get("tt1"), "synced"));
  cb(200, (const unsigned char *)old, strlen(old), ud);
  free(old);
  for (int i = 0; i < 2; i++) {
    assert(st(lib_get("tt1"), "timeOffset") == 300 && st(lib_get("tt2"), "timeOffset") == 210);
    answer_all();
    sb_pull_library(on_told, NULL);
    answer_all();
  }
  assert(st(cJSON_GetObjectItem(account, "tt1"), "timeOffset") == 300);
  sb_forget_local();
}
/* signed out, and in with another account, with the first one's library still on its way */
static void test_sign_out(void) {
  sign_in();
  cJSON_AddItemToObject(account, "tt1", item("tt1", "2020-01-01T00:00:00.000Z", 0));
  sb_pull_library(on_told, NULL);
  answer(200); /* (the titles are asked for) */
  sb_forget_local();
  store_set("authKey", "other");
  sb_pull_library(on_told, NULL); /* asked, not turned away as "already syncing" */
  assert(nAsked == 2 && told == 0);
  answer(200); /* the first account's titles */
  assert(!lib_get("tt1") && told == 1 && !toldChanged);
  cJSON_Delete(account);
  account = cJSON_CreateObject();
  cJSON_AddItemToObject(account, "tt2", item("tt2", "2020-01-01T00:00:00.000Z", 0));
  answer_all();
  assert(!lib_get("tt1") && lib_get("tt2") && !cJSON_GetObjectItem(account, "tt1") && told == 2);
  sb_forget_local();
}
/* the last change was dated by a clock ahead of this device's: watching on here still counts as newer */
static void test_clock_behind(void) {
  sign_in();
  char mt[32];
  iso(mt, sizeof mt, 3600);
  cJSON_AddItemToObject(account, "tt1", item("tt1", mt, 200));
  sb_pull_library(on_told, NULL);
  answer_all();
  Item it = { .id = "tt1", .type = "movie" };
  lib_set_progress("tt1", &it, "tt1", 5000, 6000000, 0);
  nAsked = 0; /* (not sent then: no connection) */
  assert(strcmp(str(lib_get("tt1"), "_mtime"), mt) > 0);
  sb_pull_library(on_told, NULL);
  answer_all();
  assert(st(lib_get("tt1"), "timeOffset") == 5000 && st(cJSON_GetObjectItem(account, "tt1"), "timeOffset") == 5000);
  sb_forget_local();
}
/* times are whole milliseconds, also those an older build kept with a fraction */
static void test_whole_times(void) {
  sign_in();
  cJSON_AddItemToObject(account, "tt1", item("tt1", "2020-01-01T00:00:00.000Z", 1234.567));
  sb_pull_library(on_told, NULL);
  answer_all();
  sb_pull_library(on_told, NULL);
  answer_all();
  const cJSON *up = cJSON_GetObjectItem(account, "tt1");
  assert(st(up, "timeOffset") == 1235 && !strcmp(str(up, "_mtime"), "2020-01-01T00:00:01.000Z"));
  Item it = { .id = "tt2", .type = "movie", .name = "Two" };
  lib_set_progress("tt2", &it, "tt2", 61234.567, 5999999.9, 1);
  answer_all();
  up = cJSON_GetObjectItem(account, "tt2");
  assert(st(up, "timeOffset") == 61235 && st(up, "duration") == 6000000);
  sb_forget_local();
}
/* played long ago, saved to My List today: added today */
static void test_added(void) {
  sign_in();
  cJSON *l = item("tt1", "2020-01-01T00:00:00.000Z", 0);
  cJSON_ReplaceItemInObject(l, "removed", cJSON_CreateBool(1));
  cJSON_AddItemToObject(store_branch("lib", 0), "tt1", l);
  Item it = { .id = "tt1", .type = "movie", .name = "One" };
  lib_toggle(&it);
  assert(lib_has("tt1") && strcmp(str(lib_get("tt1"), "_ctime"), "2020-01-01T00:00:00.000Z") > 0);
  answer_all();
  sb_forget_local();
}
/* no request could be made: the caller is told and the next sync works */
static void test_no_request(void) {
  sign_in();
  cJSON_AddItemToObject(account, "tt1", item("tt1", "2020-01-01T00:00:00.000Z", 0));
  refuse = 1;
  sb_pull_library(on_told, NULL);
  assert(told == 1);
  refuse = 0;
  sb_pull_library(on_told, NULL);
  answer_all();
  assert(told == 2 && lib_get("tt1"));
  sb_forget_local();
}

/* ---- a series watched on this device and on a phone ---------------------------------------------------------- */
static cJSON *list_of(int s1, int s2) { /* season 1 of s1 episodes, season 2 of s2 */
  cJSON *m = cJSON_CreateObject(), *a = cJSON_AddArrayToObject(m, "videos");
  for (int i = 0; i < s1 + s2; i++) {
    char id[24];
    int se = i < s1 ? 1 : 2, ep = i < s1 ? i + 1 : i - s1 + 1;
    snprintf(id, sizeof id, "tt1:%d:%d", se, ep);
    cJSON *v = cJSON_CreateObject();
    cJSON_AddStringToObject(v, "id", id);
    cJSON_AddNumberToObject(v, "season", se);
    cJSON_AddNumberToObject(v, "episode", ep);
    cJSON_AddStringToObject(v, "released", "2020-01-01T00:00:00.000Z");
    cJSON_AddItemToArray(a, v);
  }
  return m;
}
static void use_list(int s1, int s2) {
  cJSON_Delete(details);
  details = list_of(s1, s2);
}
static cJSON *videos(void) {
  return cJSON_GetObjectItem(details, "videos");
}
static cJSON *series(const char *marks, const char *mtime, const char *vid, double offset) {
  cJSON *it = item("tt1", mtime, offset), *s = cJSON_GetObjectItem(it, "state");
  int f[32] = { 0 };
  for (int i = 0; marks[i]; i++)
    f[i] = marks[i] == '1';
  char *w = sb_watched_bits(videos(), f);
  cJSON_AddStringToObject(s, "watched", w);
  free(w);
  cJSON_AddStringToObject(s, "lastWatched", mtime);
  cJSON_ReplaceItemInObject(s, "video_id", cJSON_CreateString(vid));
  cJSON_ReplaceItemInObject(it, "type", cJSON_CreateString("series"));
  return it;
}
static void check(int line, const cJSON *it, const char *marks, const char *vid, double offset) {
  int f[32], n = cJSON_GetArraySize(videos());
  char got[33] = "";
  sb_watched_map(it, videos(), f);
  for (int i = 0; i < n; i++)
    got[i] = f[i] ? '1' : '0';
  got[n] = 0;
  const cJSON *s = cJSON_GetObjectItem(it, "state");
  if (strcmp(got, marks) || strcmp(str(s, "video_id"), vid) || st(it, "timeOffset") != offset) {
    fprintf(stderr, "line %d: %s %s %.0f, want %s %s %.0f\n", line, got, str(s, "video_id"), st(it, "timeOffset"),
            marks, vid, offset);
    abort();
  }
}
#define HERE lib_get("tt1")
#define THERE cJSON_GetObjectItem(account, "tt1")
#define BOTH(marks, vid, offset)                \
  do {                                          \
    check(__LINE__, HERE, marks, vid, offset);  \
    check(__LINE__, THERE, marks, vid, offset); \
  } while (0)
static void in_step(const char *marks, const char *vid, double offset) { /* signed in and synced, both the same */
  sign_in();
  use_list(8, 0);
  cJSON_AddItemToObject(account, "tt1", series(marks, "2020-01-01T00:00:00.000Z", vid, offset));
  sb_pull_library(NULL, NULL);
  answer_all();
  writes = 0;
}
static void phone(const char *marks, long ahead, const char *vid, double offset) {
  char mt[32];
  iso(mt, sizeof mt, ahead);
  cJSON_DeleteItemFromObject(account, "tt1");
  cJSON_AddItemToObject(account, "tt1", series(marks, mt, vid, offset));
}
static void play(const char *vid, double offset) {
  Item it = { .id = "tt1", .type = "series" };
  lib_set_progress("tt1", &it, vid, offset, 1500000, 1);
}
static void mark(const char *vid, int on) {
  lib_set_eps_watched(HERE, videos(), &vid, 1, on);
}
static void pull(void) {
  sb_pull_library(NULL, NULL);
  answer_all();
}
static void done(void) {
  assert(!cJSON_GetObjectItem(HERE, "synced"));
  sb_forget_local();
  nAsked = 0;
}
static void test_both_changed(void) {
  /* a phone marked E2 to E4 a moment ago; one save here must not undo it */
  in_step("10000000", "tt1:1:1", 0);
  phone("11110000", -300, "tt1:1:4", 0);
  play("tt1:1:2", 60000);
  answer_all();
  BOTH("11110000", "tt1:1:2", 60000);
  pull();
  BOTH("11110000", "tt1:1:2", 60000);
  done();
  /* the phone marks while this device plays on, and one is unmarked here */
  in_step("11000000", "tt1:1:2", 0);
  play("tt1:1:3", 60000);
  answer_all();
  phone("11000110", 5, "tt1:1:3", 60000);
  play("tt1:1:3", 120000);
  mark("tt1:1:1", 0);
  answer_all();
  BOTH("01000110", "tt1:1:3", 120000);
  done();
  /* marked here, played on the phone: the marks of here, the place of there */
  in_step("10000000", "tt1:1:1", 0);
  phone("10000000", -60, "tt1:1:5", 90000);
  mark("tt1:1:2", 1);
  answer_all();
  BOTH("11000000", "tt1:1:5", 90000);
  done();
  /* unmarked on the phone, another marked here */
  in_step("11110000", "tt1:1:4", 0);
  phone("11100000", -60, "tt1:1:4", 0);
  mark("tt1:1:8", 1);
  answer_all();
  BOTH("11100001", "tt1:1:4", 0);
  done();
  /* saved to My List on the phone, played here */
  in_step("10000000", "tt1:1:1", 0);
  phone("10000000", -60, "tt1:1:1", 0);
  cJSON_ReplaceItemInObject(THERE, "name", cJSON_CreateString("New name"));
  play("tt1:1:2", 1000);
  answer_all();
  assert(!strcmp(str(HERE, "name"), "New name") && !strcmp(str(THERE, "name"), "New name"));
  done();
}
/* no connection while it was watched here: the next sync joins, and sends only once */
static void test_joined_later(void) {
  in_step("10000000", "tt1:1:1", 0);
  play("tt1:1:2", 60000);
  mark("tt1:1:2", 1);
  answer(0);
  answer_all();
  assert(!writes && cJSON_GetObjectItem(HERE, "synced"));
  phone("10010000", 60, "tt1:1:4", 5000);
  pull();
  assert(writes == 1);
  BOTH("11010000", "tt1:1:4", 5000); /* (watched there last) */
  pull();
  assert(writes == 1);
  done();
  /* the phone wrote before this device did: this device's date is the newer one, and theirs is kept all the same */
  in_step("10000000", "tt1:1:1", 0);
  phone("10010000", -600, "tt1:1:4", 5000);
  play("tt1:1:2", 60000);
  nAsked = 0; /* (the request is lost) */
  sb_account_moved(); /* (the app starts again) */
  pull();
  BOTH("10010000", "tt1:1:2", 60000);
  done();
  /* sent, but its answer never came: no join with one's own copy */
  in_step("10000000", "tt1:1:1", 0);
  mark("tt1:1:2", 1);
  answer(200);
  asked[0].cb = NULL;
  answer(200);
  mark("tt1:1:2", 0);
  answer_all();
  BOTH("10000000", "tt1:1:1", 0);
  done();
}
/* watched here while this device's clock was two days ahead, sent, then watched further on the phone: the phone's place
   is the later one, though its date is not */
static void ahead(cJSON *it) {
  char t[32];
  iso(t, sizeof t, 2 * 86400);
  cJSON_ReplaceItemInObject(it, "_mtime", cJSON_CreateString(t));
  cJSON_ReplaceItemInObject(cJSON_GetObjectItem(it, "state"), "lastWatched", cJSON_CreateString(t));
}
static void test_clock_ahead(void) {
  for (int noted = 1; noted >= 0; noted--) {
    in_step("10000000", "tt1:1:1", 0);
    play("tt1:1:2", 60000);
    answer_all();
    ahead(HERE);
    ahead(THERE);
    sb_account_moved(); /* (the app starts again, its clock is right) */
    phone("11000000", 10, "tt1:1:3", 90000);
    if (!noted) /* a library of an older build: the newer date may be a change that was never sent */
      store_remove("libNoted");
    writes = 0;
    pull();
    if (noted) {
      BOTH("11000000", "tt1:1:3", 90000);
      assert(!writes);
      /* and going on here is the newest again */
      play("tt1:1:3", 120000);
      answer_all();
      BOTH("11000000", "tt1:1:3", 120000);
    } else
      check(__LINE__, HERE, "11000000", "tt1:1:2", 60000);
    done();
  }
}
/* the episode list is not at hand: neither side is written over, and the next sync with it joins them */
static void test_no_list(void) {
  in_step("10000000", "tt1:1:1", 0);
  phone("10010000", -60, "tt1:1:1", 0);
  mark("tt1:1:2", 1);
  cJSON *d = details;
  details = NULL;
  writes = 0;
  answer(200);
  details = d;
  assert(!writes);
  check(__LINE__, HERE, "11000000", "tt1:1:1", 0);
  check(__LINE__, THERE, "10010000", "tt1:1:1", 0);
  nAsked = 0;
  pull();
  BOTH("11010000", "tt1:1:1", 0);
  done();
}
/* leaving the app: sent at once when the account was looked at a moment before, as no answer may come any more */
static void test_leaving(void) {
  in_step("10000000", "tt1:1:1", 0);
  play("tt1:1:2", 60000);
  answer_all();
  away = 1;
  play("tt1:1:2", 70000);
  assert(nAsked == 1 && !strcmp(asked[0].path, "datastorePut"));
  answer_all();
  away = 0;
  BOTH("10000000", "tt1:1:2", 70000);
  done();
}
/* the list in hand does not have the last episode seen, and is numbered otherwise: the marks stay for the day it does
 */
static void test_other_list(void) {
  in_step("00000000", "tt1:1:1", 0);
  use_list(4, 4);
  phone("11111111", -60, "tt1:2:4", 0);
  pull();
  char *was = strdup(str(cJSON_GetObjectItem(HERE, "state"), "watched"));
  use_list(12, 0);
  check(__LINE__, HERE, "000000000000", "tt1:2:4", 0);
  mark("tt1:1:9", 1);
  mark("tt1:1:10", 1);
  mark("tt1:1:10", 0);
  answer_all();
  BOTH("000000001000", "tt1:2:4", 0);
  assert(!strcmp(str(cJSON_GetObjectItem(THERE, "state"), "watched"), was));
  /* another app writes the title and drops what it does not know: this device still has it */
  writes = 0;
  cJSON_DeleteItemFromObject(cJSON_GetObjectItem(THERE, "state"), "watchedEpisodes");
  char mt[32];
  iso(mt, sizeof mt, 100);
  cJSON_ReplaceItemInObject(THERE, "_mtime", cJSON_CreateString(mt));
  pull();
  check(__LINE__, HERE, "000000001000", "tt1:2:4", 0);
  pull();
  assert(!writes); /* (nothing to send again and again) */
  use_list(4, 4);
  check(__LINE__, HERE, "11111111", "tt1:2:4", 0);
  free(was);
  done();
}
/* "Mark as watched" on the whole series by mistake, and again to take it back */
static void test_undo(void) {
  in_step("11111000", "tt1:1:6", 750000);
  cJSON *was = cJSON_Duplicate(cJSON_GetObjectItem(HERE, "state"), 1);
  for (int i = 0; i < 2; i++) { /* (also a second time) */
    lib_set_series_aired(HERE, videos(), 1);
    if (i)
      answer_all();
    check(__LINE__, HERE, "11111111", "tt1:1:6", 0);
    lib_set_series_aired(HERE, videos(), 0);
    assert(cJSON_Compare(cJSON_GetObjectItem(HERE, "state"), was, 1));
    answer_all();
    BOTH("11111000", "tt1:1:6", 750000);
  }
  cJSON_Delete(was);
  /* something watched in between: no way back, they are all unmarked as asked */
  lib_set_series_aired(HERE, videos(), 1);
  play("tt1:1:7", 1000);
  lib_set_series_aired(HERE, videos(), 0);
  answer_all();
  BOTH("00000000", "tt1:1:7", 1000);
  lib_set_series_aired(HERE, videos(), 0);
  BOTH("00000000", "tt1:1:7", 1000);
  answer_all();
  done();
}

/* Sync now says one of three things: another list, the same one, or that the account could not be asked */
static void test_addons(void) {
  sign_in();
  addonList = "[{\"transportUrl\":\"https://a.example/manifest.json\",\"manifest\":{\"id\":\"a\"}}]";
  sb_sync_addons(on_told, NULL);
  answer(200);
  assert(told == 1 && toldChanged == 1);
  sb_sync_addons(on_told, NULL);
  answer(200);
  assert(told == 2 && toldChanged == 0);
  sb_sync_addons(on_told, NULL);
  answer(0); /* no connection */
  assert(told == 3 && toldChanged == -1);
  addonList = NULL;
  sb_sync_addons(on_told, NULL);
  answer(200); /* (an error of the account's comes as an answer without a list) */
  assert(told == 4 && toldChanged == -1 && cJSON_GetArraySize(store_node("addons")) == 1);
  addonList = "[]";
  sb_sync_addons(on_told, NULL);
  answer(200); /* an empty answer takes nothing away */
  assert(told == 5 && toldChanged == 0 && cJSON_GetArraySize(store_node("addons")) == 1);
  sb_forget_local();
}
int main(void) {
  root = cJSON_CreateObject();
  test_large();
  test_changed_meanwhile();
  test_late_page();
  test_sign_out();
  test_clock_behind();
  test_whole_times();
  test_added();
  test_no_request();
  test_both_changed();
  test_joined_later();
  test_clock_ahead();
  test_no_list();
  test_leaving();
  test_other_list();
  test_undo();
  cJSON_Delete(details);
  test_addons();
  cJSON_Delete(account);
  cJSON_Delete(root);
  puts("library sync passed");
  return 0;
}

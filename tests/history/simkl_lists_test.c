/* Simkl's lists in My List (core/simkl_lists.c) with the real history.c and the library of stremio.c; the store and the
   network are stand-ins. No real account, no HTTP request. */
#include "core/history.h"
#include "core/iptv.h"
#include "core/net.h"
#include "core/simkl_lists.h"
#include "core/store.h"
#include "core/stremio.h"
#include "ui/qrcard.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ---- the store ---- */
static cJSON *root;
static unsigned serial = 1;
cJSON *store_node(const char *k) {
  return cJSON_GetObjectItemCaseSensitive(root, k);
}
int store_set_node(const char *k, cJSON *n) {
  serial++;
  if (store_node(k) == n)
    return 1;
  cJSON_DeleteItemFromObjectCaseSensitive(root, k);
  return cJSON_AddItemToObject(root, k, n);
}
cJSON *store_branch(const char *k, int array) {
  if (!store_node(k))
    store_set_node(k, cJSON_CreateObject());
  return store_node(k);
}
const char *store_get(const char *k, const char *def) {
  cJSON *v = store_node(k);
  return cJSON_IsString(v) ? v->valuestring : def;
}
static void set(const char *k, const char *v) {
  store_set_node(k, cJSON_CreateString(v));
}
void store_remove(const char *k) {
  serial++;
  cJSON_DeleteItemFromObjectCaseSensitive(root, k);
}
unsigned store_serial(void) {
  return serial;
}
void store_touch_lazy(void) {
  serial++;
}
int store_flush(void) {
  return 1;
}
void store_scope_observe(StoreScopeObserver fn) {}
int store_disconnect_scoped_key(const char *k) {
  store_remove(k);
  return 1;
}
int store_scope_replace_later(const char *s, const char *k, const cJSON *o, const cJSON *f, int d, StoreScopeDone done,
                              void *ud) {
  return 0;
}
const char *store_data_dir(void) {
  return ".";
}

/* ---- the app ---- */
static double now = 1000;
static int kids, accountPuts;
static char toasted[128];
double app_now(void) {
  return now;
}
int device_kids_active(void) {
  return kids;
}
const char *update_current(void) {
  return "1.2.3";
}
const char *T(const char *s) {
  return s;
}
void toast(const char *s, int ms, const char *k) {
  snprintf(toasted, sizeof toasted, "%s", s);
}
void qrcard_show(const QrCardOpts *o) {}
void qrcard_close(void) {}
int app_anime_on(void) {
  return 0;
}
int anime_map_alid(const char *id) {
  return 0;
}
int iptv_is_id(const char *id) {
  return 0;
}
int iptv_allowed(const char *id) {
  return 1;
}
unsigned iptv_meta_rev(void) {
  return 0;
}
int sp_local_only(void) {
  return 1;
}
void nv_push_soon(void) {
  accountPuts++;
}

/* ---- the network: one request at a time, answered by hand ---- */
static NetCb reply;
static void *context;
static int sent, isPost;
static char url[1024], data[4096], hdr[1000];
cJSON *net_json(const unsigned char *s) {
  return cJSON_Parse((const char *)s);
}
void net_json_free(cJSON *j) {
  cJSON_Delete(j);
}
static unsigned ask(const char *u, const char *b, const char *h, int post, NetCb cb, void *ud) {
  assert(!reply); /* Simkl: never two at once */
  snprintf(url, sizeof url, "%s", u);
  snprintf(data, sizeof data, "%s", b);
  snprintf(hdr, sizeof hdr, "%s", h);
  isPost = post;
  reply = cb;
  context = ud;
  return ++sent;
}
unsigned net_post_hdr_t(const char *u, const char *b, const char *type, const char *h, int t, NetCb cb, void *ud) {
  return ask(u, b, h, 1, cb, ud);
}
unsigned net_get_hdr(const char *u, const char *h, NetCb cb, void *ud) {
  return ask(u, "", h, 0, cb, ud);
}
unsigned net_post_json(const char *u, const char *b, NetCb cb, void *ud) {
  accountPuts++;
  return 1;
}
static void answer(int status, const char *body) {
  NetCb cb = reply;
  assert(cb);
  reply = NULL;
  cb(status, (const unsigned char *)body, body ? strlen(body) : 0, context);
}

/* ---- the test's own words ---- */
#define ACT(all, ptw, gone)                                                                      \
  "{\"all\":\"" all "\",\"tv_shows\":{\"plantowatch\":\"" ptw "\",\"removed_from_list\":\"" gone \
  "\"},\"movies\":{},\"anime\":{}}"
#define ROW(kind, id, imdb, name, status, added)                                                       \
  "{\"status\":\"" status "\",\"added_to_watchlist_at\":\"" added "\",\"" kind "\":{\"title\":\"" name \
  "\",\"year\":2020,\"ids\":{\"simkl\":" id ",\"imdb\":\"" imdb "\"}}}"
#define D1 "2026-01-01T00:00:00Z"
#define D2 "2026-02-02T00:00:00Z"
#define SHOWS                                                                   \
  "{\"shows\":[" ROW("show", "1", "tt0000001", "Planned", "plantowatch",        \
                     D1) "," ROW("show", "2", "tt0000002", "Begun", "watching", \
                                 D1) "," ROW("show", "3", "tt0000003", "Finished", "completed", D1) "]}"
#define MOVIES "{\"movies\":[" ROW("movie", "4", "tt0000004", "Film", "plantowatch", D1) "]}"
static void tick(double s) {
  now += s;
  simkl_lists_tick();
}
static void later(void) { /* the half hour between two looks is over */
  cJSON *at = cJSON_GetObjectItem(store_node(SIMKL_LISTS_DATA), "at");
  if (at)
    cJSON_SetNumberValue(at, (double)time(NULL) - 3600);
  now += 7300;
  simkl_lists_want();
  simkl_lists_tick();
}
static void sign_in(const char *token) {
  char j[200];
  snprintf(j, sizeof j, "{\"service\":\"simkl\",\"client\":\"sim\",\"token\":\"%s\"}", token);
  store_set_node("watchHistoryGrant", cJSON_Parse(j));
}
static void turn(int on) {
  set(SIMKL_LISTS_KEY, on ? "true" : "false");
  simkl_lists_switched();
}
static void first_pull(void) {
  tick(1);
  assert(strstr(url, "/sync/activities?client_id=sim&app-name=stremio-origin&app-version=1.2.3") && !isPost);
  assert(strstr(hdr, "User-Agent: stremio-origin/1.2.3") && strstr(hdr, "Bearer "));
  answer(200, ACT("2026-02-20T00:00:00Z", "p1", "r1"));
  assert(strstr(url, "/sync/all-items/shows?"));
  answer(200, SHOWS);
  assert(strstr(url, "/sync/all-items/movies?"));
  answer(200, MOVIES);
  assert(strstr(url, "/sync/all-items/anime?"));
  answer(200, "{}");
  assert(!reply);
}
static void fresh(void) {
  cJSON_Delete(root);
  root = cJSON_Parse("{\"lib\":{\"tt0000009\":{\"_id\":\"tt0000009\",\"type\":\"movie\",\"name\":\"Mine\","
                     "\"removed\":false,\"temp\":false}}}");
  serial++;
  reply = NULL;
  toasted[0] = 0;
  sent = accountPuts = kids = 0;
  simkl_lists_forget();
  now += 10000;
  sign_in("one");
}
static void library_untouched(void) {
  assert(cJSON_GetArraySize(store_node("lib")) == 1 && lib_saved("tt0000009") && !accountPuts);
}
static Item item(const char *id, const char *type) {
  Item it;
  memset(&it, 0, sizeof it);
  snprintf(it.id, sizeof it.id, "%s", id);
  snprintf(it.type, sizeof it.type, "%s", type);
  snprintf(it.name, sizeof it.name, "Title");
  return it;
}

int main(void) {
  /* off (as it comes): nothing is asked and nothing shown, whatever is saved */
  fresh();
  simkl_lists_want();
  tick(1);
  Item film = item("tt0000004", "movie");
  lib_toggle(&film);
  tick(3);
  assert(!sent && !simkl_lists_count());

  /* signed out, or Trakt, or Kids mode: the same with the setting on */
  fresh();
  history_disconnect();
  turn(1);
  tick(1);
  store_set_node("watchHistoryGrant", cJSON_Parse("{\"service\":\"trakt\",\"client\":\"c\",\"token\":\"t\"}"));
  turn(1);
  tick(1);
  sign_in("one");
  kids = 1;
  turn(1);
  tick(1);
  assert(!sent && !simkl_lists_count());

  /* on: Plan to Watch and Watching are shown, the library and the account stay as they were */
  fresh();
  turn(1);
  first_pull();
  assert(simkl_lists_count() == 3 && lib_has("tt0000001") && lib_has("tt0000002") && lib_has("tt0000004"));
  assert(!lib_has("tt0000003") && !lib_saved("tt0000001"));
  library_untouched();
  kids = 1; /* (the lock is in the store: its serial moves) */
  serial++;
  assert(!simkl_lists_count() && !lib_has("tt0000001"));
  kids = 0;
  serial++;
  /* within the half hour nothing is asked again; after it, one small request when nothing moved */
  int before = sent;
  simkl_lists_want();
  tick(100);
  assert(sent == before);
  later();
  answer(200, ACT("2026-02-20T00:00:00Z", "p1", "r1"));
  assert(sent == before + 1 && !reply && simkl_lists_count() == 3);
  /* what changed comes alone, from the date of the last look */
  later();
  answer(200, ACT("2026-02-21T00:00:00Z", "p2", "r1"));
  assert(strstr(url, "/sync/all-items?") && strstr(url, "&date_from=2026-02-20T00:00:00Z"));
  reply = NULL;

  /* failed, empty, half and unreadable answers take nothing away */
  fresh();
  turn(1);
  first_pull();
  const char *bad[] = { NULL, "", "null", "[]", "{\"error\":\"x\"}", "{\"shows\":[{\"status\":", "{\"shows\":7}" };
  for (int i = 0; i < 14; i++) {
    later();
    answer(i < 7 ? 200 : 500, bad[i % 7]);
    assert(!reply && simkl_lists_count() == 3);
    later();
    answer(200, ACT("2026-03-01T00:00:00Z", "p1", "r2"));
    assert(strstr(url, "&extended=simkl_ids_only"));
    answer(i < 7 ? 200 : 503, bad[i % 7]);
    assert(!reply && simkl_lists_count() == 3);
    library_untouched();
  }
  /* ... nor a whole answer without one title in it; the library is then asked for again, and believed */
  later();
  answer(200, ACT("2026-03-01T00:00:00Z", "p1", "r2"));
  answer(200, "{}");
  assert(!reply && simkl_lists_count() == 3);
  later();
  answer(200, ACT("2026-03-01T00:00:00Z", "p1", "r2"));
  assert(strstr(url, "/sync/all-items/shows?"));
  answer(200, SHOWS);
  answer(500, NULL); /* half of it: nothing of it counts */
  assert(!reply && simkl_lists_count() == 3 && lib_has("tt0000004"));
  before = sent;
  simkl_lists_want();
  tick(1200);
  assert(sent == before); /* (a whole library is not asked for over and over) */
  later();
  answer(200, ACT("2026-03-01T00:00:00Z", "p1", "r2"));
  answer(200, SHOWS);
  answer(200, "{\"movies\":[]}");
  answer(200, "{\"anime\":[]}");
  assert(simkl_lists_count() == 2 && !lib_has("tt0000004"));
  library_untouched();
  /* a change and a removal at Simkl */
  later();
  answer(200, ACT("2026-03-02T00:00:00Z", "p3", "r3"));
  assert(strstr(url, "/sync/all-items?") && strstr(url, "&date_from=2026-03-01T00:00:00Z"));
  answer(200, "{\"shows\":[" ROW("show", "1", "tt0000001", "Planned", "completed",
                                 D1) "],\"movies\":[" ROW("movie", "5", "tt0000005", "New", "plantowatch", D2) "]}");
  answer(200, "{\"shows\":[{\"show\":{\"ids\":{\"simkl\":1}}},{\"show\":{\"ids\":{\"simkl\":3}}}],"
              "\"movies\":[{\"movie\":{\"ids\":{\"simkl\":5}}}]}");
  assert(!reply && simkl_lists_count() == 1 && lib_has("tt0000005"));
  library_untouched();
  /* a title of the library that Simkl lists too, then lists no more, stays in the library */
  Item it = item("tt0000005", "movie");
  store_set_node("lib", cJSON_Parse("{\"tt0000005\":{\"_id\":\"tt0000005\",\"type\":\"movie\",\"name\":\"New\","
                                    "\"removed\":false,\"temp\":false}}"));
  later();
  answer(200, ACT("2026-03-03T00:00:00Z", "p3", "r4"));
  answer(200, "{\"shows\":[{\"show\":{\"ids\":{\"simkl\":1}}}]}");
  assert(!simkl_lists_count() && lib_saved("tt0000005"));

  /* taken off My List here: Simkl is not told, and its next answers do not bring it back until it is added there anew
   */
  fresh();
  turn(1);
  first_pull();
  before = sent;
  it = item("tt0000001", "series");
  lib_toggle(&it);
  assert(!lib_has("tt0000001") && !lib_get("tt0000001") && lib_has("tt0000004"));
  tick(5);
  assert(sent == before);
  library_untouched();
  later();
  answer(200, ACT("2026-03-01T00:00:00Z", "p2", "r1"));
  answer(200, SHOWS);
  assert(!lib_has("tt0000001") && lib_has("tt0000004"));
  later();
  answer(200, ACT("2026-03-02T00:00:00Z", "p3", "r1"));
  answer(200, "{\"shows\":[" ROW("show", "1", "tt0000001", "Planned", "plantowatch", D2) "]}");
  assert(lib_has("tt0000001"));

  /* saved here: added to Plan to Watch, after a look at what Simkl has now */
  it = item("tt0000007", "movie");
  lib_toggle(&it);
  tick(1);
  assert(!reply);
  tick(1);
  assert(strstr(url, "/sync/activities?"));
  answer(200, ACT("2026-03-02T00:00:00Z", "p3", "r1"));
  assert(isPost && strstr(url, "/sync/add-to-list?") &&
         strstr(data, "\"movies\":[{\"to\":\"plantowatch\",\"ids\":{\"imdb\":\"tt0000007\"}}]") &&
         strstr(data, "\"shows\":[]"));
  answer(201, "{\"added\":{\"movies\":[{\"to\":\"plantowatch\"}],\"shows\":[]},\"not_found\":{}}");
  assert(!reply && !toasted[0] && lib_saved("tt0000007"));
  /* removed again: nothing is sent */
  before = sent;
  lib_toggle(&it);
  tick(5);
  assert(sent == before && !lib_has("tt0000007"));
  /* Simkl lists it from now on, as it was added from here: it stays off My List, until it is added there once more */
  later();
  answer(200, ACT("2026-03-03T00:00:00Z", "p3b", "r1"));
  answer(200, "{\"movies\":[" ROW("movie", "7", "tt0000007", "Title", "plantowatch", D2) "]}");
  assert(!lib_has("tt0000007") && lib_has("tt0000004"));
  later();
  answer(200, ACT("2026-03-03T10:00:00Z", "p3c", "r1"));
  answer(200, "{\"movies\":[" ROW("movie", "7", "tt0000007", "Title", "plantowatch", "2999-01-01T00:00:00Z") "]}");
  assert(lib_has("tt0000007") && !lib_saved("tt0000007"));
  it = item("tt0000040", "movie");
  before = sent;
  /* saved and taken off again within the moment: neither */
  lib_toggle(&it);
  lib_toggle(&it);
  tick(5);
  assert(sent == before);
  /* one Simkl has as Completed, even since a minute ago on another device, stays Completed there */
  it = item("tt0000003", "series");
  lib_toggle(&it);
  it = item("tt0000008", "movie");
  lib_toggle(&it);
  tick(2);
  answer(200, ACT("2026-03-04T00:00:00Z", "p4", "r1"));
  answer(200, "{\"movies\":[" ROW("movie", "8", "tt0000008", "Seen", "completed", D2) "]}");
  assert(!reply && !toasted[0] && lib_saved("tt0000003") && lib_saved("tt0000008"));
  /* not added: said, and the title stays saved here */
  const char *no[] = { "{\"added\":{\"movies\":[],\"shows\":[]},\"not_found\":{\"movies\":[{}]}}", NULL, "{" };
  for (int i = 0; i < 3; i++) {
    char id[16];
    snprintf(id, sizeof id, "tt000001%d", i);
    it = item(id, "movie");
    toasted[0] = 0;
    lib_toggle(&it);
    tick(2);
    answer(200, ACT("2026-03-04T00:00:00Z", "p4", "r1"));
    assert(isPost);
    answer(i == 1 ? 500 : 201, no[i]);
    assert(!strcmp(toasted, "Could not add it to Simkl") && lib_saved(id) && !reply);
  }
  /* another app's write is running there: asked once more in a moment, and what was taken off My List meanwhile is not
   */
  it = item("tt0000015", "movie");
  toasted[0] = 0;
  lib_toggle(&it);
  Item off = item("tt0000016", "movie");
  lib_toggle(&off);
  tick(2);
  answer(200, ACT("2026-03-04T00:00:00Z", "p4", "r1"));
  assert(isPost && strstr(data, "tt0000015") && strstr(data, "tt0000016"));
  lib_toggle(&off);
  answer(400, "{\"error\":\"RATE_LIMIT\"}");
  tick(2);
  assert(!reply && !toasted[0]);
  tick(9);
  answer(200, ACT("2026-03-04T00:00:00Z", "p4", "r1"));
  assert(isPost && strstr(data, "tt0000015") && !strstr(data, "tt0000016"));
  answer(400, "{\"error\":\"rate_limit\"}"); /* (still: said then) */
  assert(!strcmp(toasted, "Could not add it to Simkl"));
  tick(20);
  assert(!reply);
  /* one saved in that moment goes with it, not before; and a try that never got to the write is no second one */
  it = item("tt0000017", "movie");
  lib_toggle(&it);
  tick(2);
  answer(200, ACT("2026-03-04T00:00:00Z", "p4", "r1"));
  answer(400, "{\"error\":\"rate_limit\"}");
  it = item("tt0000018", "movie");
  lib_toggle(&it);
  tick(3);
  assert(!reply);
  tick(8);
  answer(200, ACT("2026-03-04T00:00:00Z", "p4", "r1"));
  assert(isPost && strstr(data, "tt0000017") && strstr(data, "tt0000018"));
  answer(201, "{\"added\":{\"movies\":[{},{}],\"shows\":[]}}");
  for (int i = 0; i < 2; i++) { /* the wait ends with no answer about what Simkl has, or with the title taken off */
    it = item("tt0000019", "movie");
    lib_toggle(&it);
    tick(2);
    answer(200, ACT("2026-03-04T00:00:00Z", "p4", "r1"));
    answer(400, "{\"error\":\"rate_limit\"}");
    if (i)
      lib_toggle(&it);
    tick(11);
    if (!i)
      answer(0, NULL);
    assert(!reply);
    Item next = item(i ? "tt0000022" : "tt0000023", "movie");
    toasted[0] = 0;
    lib_toggle(&next);
    tick(2);
    answer(200, ACT("2026-03-04T00:00:00Z", "p4", "r1"));
    answer(400, "{\"error\":\"rate_limit\"}");
    assert(!toasted[0]);
    tick(11);
    answer(200, ACT("2026-03-04T00:00:00Z", "p4", "r1"));
    answer(201, "{\"added\":{\"movies\":[{}],\"shows\":[]}}");
    assert(!toasted[0] && !reply);
    if (!i)
      lib_toggle(&it); /* (as it was) */
  }
  /* no answer about what Simkl has: nothing is added blindly */
  it = item("tt0000020", "movie");
  toasted[0] = 0;
  lib_toggle(&it);
  tick(2);
  answer(0, NULL);
  assert(!reply && !strcmp(toasted, "Could not add it to Simkl") && lib_saved("tt0000020"));
  /* too many requests: left alone for two hours */
  later();
  answer(429, NULL);
  before = sent;
  simkl_lists_want();
  tick(3600);
  it = item("tt0000021", "movie");
  lib_toggle(&it);
  tick(2);
  assert(sent == before);

  /* another profile while an answer is on its way: it is not the new one's, and what was saved goes to nobody else */
  fresh();
  turn(1);
  first_pull();
  it = item("tt0000030", "movie");
  lib_toggle(&it);
  tick(2);
  assert(reply);
  cJSON *mine = cJSON_DetachItemFromObject(root, SIMKL_LISTS_DATA);
  sign_in("two");
  assert(!simkl_lists_count());
  answer(200, ACT("2026-03-02T00:00:00Z", "p3", "r1"));
  assert(!reply && !store_node(SIMKL_LISTS_DATA));
  simkl_lists_want();
  tick(1);
  assert(strstr(hdr, "Bearer two"));
  answer(200, ACT("2026-03-02T00:00:00Z", "p3", "r1"));
  answer(200, "{\"shows\":[]}");
  answer(200, "null"); /* (nothing, as older apps are told it) */
  answer(200, "null");
  assert(!reply && !simkl_lists_count() && store_node(SIMKL_LISTS_DATA));
  /* the first one's kept answer is not shown to the second either, and is back with the first */
  store_set_node(SIMKL_LISTS_DATA, mine);
  assert(!simkl_lists_count());
  sign_in("one");
  assert(simkl_lists_count() == 3);
  /* disconnected: gone, with the setting */
  history_disconnect();
  simkl_lists_forget();
  assert(!simkl_lists_count() && !store_node(SIMKL_LISTS_DATA) && !store_node(SIMKL_LISTS_KEY));

  /* a token that ran out is renewed first, by one request, and quietly when it cannot be */
  fresh();
  store_set_node(
      "watchHistoryGrant",
      cJSON_Parse("{\"service\":\"simkl\",\"client\":\"builtin\",\"token\":\"old\",\"refresh\":\"r\",\"expires\":1}"));
  turn(1);
  tick(1);
  assert(isPost && strstr(url, "/oauth2/token?") && strstr(data, "refresh_token=r"));
  answer(500, NULL);
  before = sent;
  tick(10);
  tick(10);
  assert(sent == before && !toasted[0]);
  tick(30);
  tick(700);
  turn(1);
  tick(1);
  assert(strstr(url, "/oauth2/token?"));
  answer(200, "{\"access_token\":\"new\",\"refresh_token\":\"r\",\"expires_in\":600}");
  tick(1);
  assert(strstr(url, "/sync/activities?") && strstr(hdr, "Bearer new"));
  puts("simkl lists tests passed");
}

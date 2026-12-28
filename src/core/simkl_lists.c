/* Simkl's rules for reading lists (api.simkl.org/guides/sync), which an app that breaks them loses its id over: ask
   /sync/activities first; the whole library once, one type after the other; then only what changed since (date_from),
   and the ids alone when something was removed; never from a timer with nobody there. What is kept: for every title of
   the user's its Simkl id, with the title when it is shown here, else just its IMDb id: that is how a title saved
   here is known to be Completed, On Hold or Dropped there, where adding it would move it to Plan to Watch. */
#include "core/simkl_lists.h"
#include "core/app.h"
#include "core/history.h"
#include "core/i18n.h"
#include "core/json.h"
#include "core/kidslock.h"
#include "core/net.h"
#include "core/store.h"
#include "core/stremio.h"
#include <stdint.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#define EVERY 1800 /* seconds between two looks (Simkl: 15 to 30 minutes) */
#define SAVES 16

enum { IDLE, TOKEN, ACTIVITY, PULL, DELTA, IDS, ADD };
static const char *const TYPES[3] = { "shows", "movies", "anime" };
static const char *const BLOCKS[3] = { "tv_shows", "movies", "anime" };

static struct {
  int step, type, changed, removed, again, sent;
  unsigned gen, owner;
  cJSON *snap, *items; /* the new answer, put in the store only once all of it came */
  double until;
} run;
typedef struct {
  char id[24];
  int movie, anime;
  unsigned owner;
} Save;
static Save saves[SAVES], out[SAVES]; /* out: those of the request on its way */
static int nsaves, nout, twice, wanted, now_; /* twice: this is their second time */
static unsigned version;
static double savedAt, lookAt, waitUntil, blockedUntil;

static int on(void) {
  return !strcmp(store_get(SIMKL_LISTS_KEY, "false"), "true") && !device_kids_active() &&
         history_service() == HISTORY_SIMKL;
}
/* the kept answer, if it is this grant's (another account signed in: it is nobody's) */
static cJSON *kept(void) {
  cJSON *n = store_node(SIMKL_LISTS_DATA);
  return cJSON_IsObject(n) && (unsigned)js_num(n, "owner", 0) == history_simkl_owner() ? n : NULL;
}
static cJSON *kept_items(void) {
  return cJSON_GetObjectItemCaseSensitive(kept(), "items");
}

/* ---- what is shown ---- */
static void changed(void) {
  version++;
  lib_invalidate();
}
unsigned simkl_lists_version(void) {
  return version;
}
static struct {
  unsigned serial;
  const cJSON **at;
  int n;
} ix;
static int by_id(const void *a, const void *b) {
  return strcmp(js_str(*(const cJSON *const *)a, "_id", ""), js_str(*(const cJSON *const *)b, "_id", ""));
}
static void index_make(void) {
  if (ix.serial == store_serial())
    return;
  ix.serial = store_serial();
  ix.n = 0;
  const cJSON *items = on() ? kept_items() : NULL, *it;
  int n = cJSON_GetArraySize(items), m = 0;
  const cJSON **at = n ? realloc(ix.at, sizeof *at * (size_t)n) : NULL;
  if (!at)
    return;
  ix.at = at;
  cJSON_ArrayForEach(it, items)
    if (cJSON_IsObject(it) && !js_bool(it, "hidden", 0))
      at[m++] = it;
  qsort(at, (size_t)m, sizeof *at, by_id);
  for (int i = 0; i < m; i++) /* (the seasons of an anime are titles of their own at Simkl, under one IMDb id) */
    if (!ix.n || by_id(&at[ix.n - 1], &at[i]))
      at[ix.n++] = at[i];
}
int simkl_lists_count(void) {
  index_make();
  return ix.n;
}
const cJSON *simkl_lists_at(int i) {
  index_make();
  return i >= 0 && i < ix.n ? ix.at[i] : NULL;
}
int simkl_lists_has(const char *id) {
  index_make();
  int lo = 0, hi = id ? ix.n : 0;
  while (lo < hi) {
    int mid = (lo + hi) / 2, c = strcmp(js_str(ix.at[mid], "_id", ""), id);
    if (!c)
      return 1;
    if (c < 0)
      lo = mid + 1;
    else
      hi = mid;
  }
  return 0;
}

/* ---- the answers ---- */
static void drop(void) {
  cJSON_Delete(run.snap);
  cJSON_Delete(run.items);
  unsigned gen = run.gen + 1;
  memset(&run, 0, sizeof run);
  run.gen = gen;
}
static void fail(int status) {
  int full = run.step == PULL; /* (a whole library that did not come is not asked for over and over) */
  drop();
  wanted = now_ = 0;
  waitUntil = app_now() + (status == 429 ? 7200 : full ? 1800 : 600);
  if (status == 429 || full)
    blockedUntil = waitUntil;
  if (nsaves)
    toast(status == 401 || status == 403 ? T("Reconnect watch history in Settings") : T("Could not add it to Simkl"),
          3500, NULL);
  nsaves = twice = 0;
}
static int imdb_ok(const char *s) {
  size_t n = strlen(s);
  return n > 2 && n < 20 && !strncmp(s, "tt", 2) && strspn(s + 2, "0123456789") == n - 2;
}
static const cJSON *simkl_id(const cJSON *row, const cJSON **title) {
  static const char *const K[3] = { "show", "movie", "anime" };
  const cJSON *t = NULL;
  for (int i = 0; i < 3 && !t; i++)
    t = js_obj(row, K[i]);
  *title = t;
  const cJSON *id = cJSON_GetObjectItemCaseSensitive(js_obj(t, "ids"), "simkl");
  return cJSON_IsNumber(id) && id->valuedouble > 0 ? id : NULL;
}
static void merge(int type, const cJSON *rows) {
  const cJSON *row, *t;
  int replace = run.step == DELTA;
  cJSON_ArrayForEach(row, rows) {
    const cJSON *sid = simkl_id(row, &t);
    if (!sid)
      continue;
    const char *imdb = js_str(js_obj(t, "ids"), "imdb", ""), *status = js_str(row, "status", ""),
               *name = js_str(t, "title", ""), *added = js_str(row, "added_to_watchlist_at", "");
    int movie = type == 1 || (type == 2 && !strcmp(js_str(row, "anime_type", ""), "movie"));
    char key[24], year[12] = "";
    snprintf(key, sizeof key, "%.0f", sid->valuedouble);
    if (js_num(t, "year", 0) > 0)
      snprintf(year, sizeof year, "%d", (int)js_num(t, "year", 0));
    cJSON *o;
    if (imdb_ok(imdb) && *name && (!strcmp(status, "plantowatch") || !strcmp(status, "watching"))) {
      o = cJSON_CreateObject();
      cJSON_AddStringToObject(o, "_id", imdb);
      cJSON_AddStringToObject(o, "type", movie ? "movie" : "series");
      cJSON_AddStringToObject(o, "name", name);
      cJSON_AddStringToObject(o, "year", year);
      cJSON_AddStringToObject(o, "_ctime", added);
      cJSON_AddStringToObject(o, "_mtime", added);
      cJSON_AddStringToObject(o, "simkl", status);
    } else
      o = cJSON_CreateString(imdb_ok(imdb) ? imdb : type == 2 ? "anime" : "");
    if (replace)
      cJSON_DeleteItemFromObjectCaseSensitive(run.items, key);
    cJSON_AddItemToObject(run.items, key, o);
    run.changed = 1;
  }
}
static int by_num(const void *a, const void *b) {
  double x = *(const double *)a, y = *(const double *)b;
  return x < y ? -1 : x > y;
}
/* the ids the user has now: the others left Simkl. An answer with no title at all, or one that cannot be read whole, is
   not believed: everything stays, and the next look asks for the whole library again */
static void only_these(const cJSON *j) {
  int cap = 0, n = 0, bad = 0;
  const cJSON *row, *t;
  for (int i = 0; i < 3; i++)
    cap += cJSON_GetArraySize(js_arr(j, TYPES[i]));
  double *have = cap ? malloc(sizeof *have * (size_t)cap) : NULL;
  for (int i = 0; i < 3 && have; i++)
    cJSON_ArrayForEach(row, js_arr(j, TYPES[i])) {
      const cJSON *id = simkl_id(row, &t);
      if (id)
        have[n++] = id->valuedouble;
      else
        bad = 1;
    }
  if (!n || bad)
    run.again = 1;
  else {
    qsort(have, (size_t)n, sizeof *have, by_num);
    for (cJSON *it = run.items->child, *next; it; it = next) {
      next = it->next;
      double id = atof(it->string);
      if (!bsearch(&id, have, (size_t)n, sizeof *have, by_num)) {
        cJSON_Delete(cJSON_DetachItemViaPointer(run.items, it));
        run.changed = 1;
      }
    }
  }
  free(have);
}
static int moved(const cJSON *old, const char *const *keys, int n) {
  for (int i = 0; i < 3; i++)
    for (int k = 0; k < n; k++)
      if (strcmp(js_str(js_obj(old, BLOCKS[i]), keys[k], ""), js_str(js_obj(run.snap, BLOCKS[i]), keys[k], "")))
        return 1;
  return 0;
}

static void answered(int status, const unsigned char *body, size_t len, void *ud);
static void ask(int step, const char *path, const char *query, const char *body) {
  run.step = step;
  if (!history_simkl_send(path, query, body, answered, (void *)(uintptr_t)run.gen))
    fail(0);
}
static void ask_ids(void) {
  ask(IDS, "/sync/all-items", "extended=simkl_ids_only", NULL);
}
static void ask_type(int type) {
  char path[40];
  run.type = type;
  snprintf(path, sizeof path, "/sync/all-items/%s", TYPES[type]);
  ask(PULL, path, NULL, NULL);
}

/* what was saved here and Simkl has under no status goes to Plan to Watch, all in one request */
static void add_saves(void) {
  cJSON *body = cJSON_CreateObject(), *list[2], *items = kept_items(), *it;
  list[0] = cJSON_AddArrayToObject(body, "shows");
  list[1] = cJSON_AddArrayToObject(body, "movies");
  int missed = 0;
  run.sent = nout = 0;
  for (int i = 0; i < nsaves; i++) {
    int known = saves[i].owner != run.owner, unsure = 0;
    cJSON_ArrayForEach(it, items) {
      const char *id = cJSON_IsString(it) ? it->valuestring : js_str(it, "_id", "");
      known |= !strcmp(id, saves[i].id);
      unsure |= saves[i].anime && !strcmp(id, "anime"); /* (an anime Simkl names no IMDb id for: this one, maybe) */
    }
    if (known || unsure) {
      missed |= !known;
      continue;
    }
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "to", "plantowatch");
    cJSON_AddStringToObject(cJSON_AddObjectToObject(o, "ids"), "imdb", saves[i].id);
    cJSON_AddItemToArray(list[saves[i].movie], o);
    out[nout++] = saves[i];
    run.sent++;
  }
  nsaves = 0;
  if (missed)
    toast(T("Could not add it to Simkl"), 3500, NULL);
  char *s = run.sent ? cJSON_PrintUnformatted(body) : NULL;
  cJSON_Delete(body);
  if (s) {
    ask(ADD, "/sync/add-to-list", NULL, s);
    if (run.step != ADD) /* (it could not be sent) */
      toast(T("Could not add it to Simkl"), 3500, NULL);
    free(s);
  } else
    drop();
}

/* taken off My List here, and not added anew at Simkl since: known from the kept answer (was), or from the library,
   where a title saved and then removed is still written down with its time (both are UTC, in the same form) */
static int off_list(const cJSON *it, const cJSON *was) {
  const char *added = js_str(it, "_ctime", "");
  if (js_bool(was, "hidden", 0) &&
      (strcmp(js_str(it, "simkl", ""), "plantowatch") || !strcmp(added, js_str(was, "_ctime", ""))))
    return 1;
  const cJSON *l = lib_get(js_str(it, "_id", ""));
  return l && js_bool(l, "removed", 0) && !js_bool(l, "temp", 0) && strncmp(js_str(l, "_mtime", ""), added, 19) > 0;
}
/* everything came: kept */
static void finish(void) {
  cJSON *old = kept(), *it;
  wanted = now_ = 0;
  if (run.items) {
    cJSON *hidden = cJSON_CreateObject(); /* (few: looked up by name, where the whole answer can be thousands) */
    cJSON_ArrayForEach(it, cJSON_GetObjectItemCaseSensitive(old, "items"))
      if (js_bool(it, "hidden", 0))
        cJSON_AddItemToObject(hidden, it->string, cJSON_Duplicate(it, 1));
    cJSON_ArrayForEach(it, run.items)
      if (cJSON_IsObject(it) && !js_bool(it, "hidden", 0) &&
          off_list(it, cJSON_GetObjectItemCaseSensitive(hidden, it->string)))
        cJSON_AddBoolToObject(it, "hidden", 1);
    cJSON_Delete(hidden);
    cJSON *n = cJSON_CreateObject();
    cJSON_AddNumberToObject(n, "owner", run.owner);
    cJSON_AddNumberToObject(n, "at", (double)time(NULL));
    if (!run.again)
      cJSON_AddItemToObject(n, "snap", run.snap);
    else
      cJSON_Delete(run.snap);
    cJSON_AddItemToObject(n, "items", run.items);
    run.snap = run.items = NULL;
    store_set_node(SIMKL_LISTS_DATA, n);
    if (run.changed)
      changed();
  } else if (old) {
    cJSON *at = cJSON_GetObjectItemCaseSensitive(old, "at");
    if (at)
      cJSON_SetNumberValue(at, (double)time(NULL));
    store_touch_lazy();
  }
  if (nsaves)
    add_saves();
  else
    drop();
}

static void got_activity(const cJSON *j) {
  static const char *const LISTS[] = { "watching", "plantowatch", "hold", "completed", "dropped", "notinteresting" };
  static const char *const GONE[] = { "removed_from_list" };
  for (int i = 0; i < 3; i++)
    if (!js_obj(j, BLOCKS[i])) {
      fail(0);
      return;
    }
  run.snap = cJSON_Duplicate(j, 1);
  const cJSON *old = js_obj(kept(), "snap"), *items = kept_items();
  const char *since = js_str(old, "all", "");
  int date = *since && strspn(since, "0123456789-:.TZ+") == strlen(since) && strlen(since) < 40;
  if (strcmp(since, js_str(j, "all", "")) ? !date || !cJSON_IsObject(items) : !old) { /* (no date to go on from) */
    run.items = cJSON_CreateObject();
    run.changed = 1;
    ask_type(0);
    return;
  }
  if (!strcmp(since, js_str(j, "all", ""))) {
    finish();
    return;
  }
  run.items = cJSON_Duplicate(items, 1);
  run.removed = moved(old, GONE, 1);
  char query[80];
  if (moved(old, LISTS, 6)) {
    snprintf(query, sizeof query, "date_from=%s", since);
    ask(DELTA, "/sync/all-items", query, NULL);
  } else if (run.removed)
    ask_ids();
  else
    finish();
}

/* Simkl takes one write at a time for each user, and says 400 "rate_limit" while another app's runs: once more in a
   moment */
static int add_again(const cJSON *j, int status) {
  if (status != 400 || twice || strcasecmp(js_str(j, "error", ""), "rate_limit"))
    return 0;
  twice = 1;
  for (int i = 0; i < nout && nsaves < SAVES; i++) {
    int there = 0;
    for (int k = 0; k < nsaves; k++)
      there |= !strcmp(saves[k].id, out[i].id);
    if (!there)
      saves[nsaves++] = out[i];
  }
  savedAt = app_now() + 8;
  return 1;
}

static void answered(int status, const unsigned char *body, size_t len, void *ud) {
  (void)len;
  if ((unsigned)(uintptr_t)ud != run.gen)
    return;
  if (!on() || history_simkl_owner() != run.owner) { /* (another profile's now, or nobody's) */
    drop();
    return;
  }
  cJSON *j = status >= 200 && status < 300 && body ? net_json(body) : NULL;
  int step = run.step;
  /* (nothing of what was asked for: Simkl says null for {} to the apps it has known longest. Not believed where it
     would take every title away) */
  int none = status == 200 && cJSON_IsNull(j) && (step == PULL || step == DELTA);
  int ok = none || (cJSON_IsObject(j) && !cJSON_GetObjectItemCaseSensitive(j, "error"));
  for (int i = 0; i < 3 && ok && run.step != ADD && run.step != ACTIVITY; i++) {
    const cJSON *a = cJSON_GetObjectItemCaseSensitive(j, TYPES[i]);
    ok = !a || cJSON_IsArray(a);
  }
  if (step == ADD) {
    const cJSON *a = js_obj(j, "added");
    cJSON *why = status == 400 && body ? net_json(body) : NULL;
    int later = add_again(why, status);
    if (why)
      net_json_free(why);
    if (!later) {
      twice = 0;
      if (!ok || cJSON_GetArraySize(js_arr(a, "movies")) + cJSON_GetArraySize(js_arr(a, "shows")) < run.sent)
        toast(status == 401 || status == 403 ? T("Reconnect watch history in Settings")
                                             : T("Could not add it to Simkl"),
              3500, NULL);
    }
    drop();
  } else if (!ok)
    fail(status);
  else if (step == ACTIVITY)
    got_activity(j);
  else if (step == PULL) {
    merge(run.type, js_arr(j, TYPES[run.type]));
    if (run.type < 2)
      ask_type(run.type + 1);
    else
      finish();
  } else if (step == DELTA) {
    for (int i = 0; i < 3; i++)
      merge(i, js_arr(j, TYPES[i]));
    if (run.removed)
      ask_ids();
    else
      finish();
  } else {
    only_these(j);
    finish();
  }
  if (j)
    net_json_free(j);
}

/* ---- when ---- */
void simkl_lists_want(void) {
  wanted = 1;
}
void simkl_lists_switched(void) {
  now_ = on();
  waitUntil = blockedUntil;
  changed();
}
void simkl_lists_forget(void) {
  drop();
  nsaves = twice = 0;
  store_remove(SIMKL_LISTS_KEY);
  store_remove(SIMKL_LISTS_DATA);
  changed();
}
void simkl_lists_tick(void) {
  double now = app_now();
  if (now < lookAt)
    return;
  lookAt = now + 0.25;
  if (!on()) {
    if (run.step)
      drop();
    nsaves = twice = 0;
    return;
  }
  unsigned owner = history_simkl_owner();
  if (run.step && run.owner != owner)
    drop();
  if (run.step == TOKEN) {
    if (history_simkl_ready(0))
      ask(ACTIVITY, "/sync/activities", NULL, NULL);
    else if (now > run.until)
      fail(0);
    return;
  }
  if (run.step)
    return;
  int save = nsaves && now - savedAt >= 1.5; /* (a second thought, or the next title, comes with it) */
  if (!save) {
    const cJSON *k = kept();
    double age = (double)time(NULL) - js_num(k, "at", 0);
    if (!now_ && !(wanted && (!k || age < 0 || age >= EVERY))) {
      wanted = 0;
      return;
    }
    if (now < waitUntil)
      return;
  } else if (now < blockedUntil) {
    nsaves = twice = 0;
    toast(T("Could not add it to Simkl"), 3500, NULL);
    return;
  }
  run.owner = owner;
  run.step = TOKEN;
  run.until = now + 30;
  if (history_simkl_ready(1))
    ask(ACTIVITY, "/sync/activities", NULL, NULL);
}

/* ---- My List's own changes ---- */
static void unsave(const char *id) {
  for (int i = 0; i < nsaves; i++)
    if (!strcmp(saves[i].id, id))
      saves[i--] = saves[--nsaves];
  if (!nsaves && run.step != ADD) /* (what waited for its second try is gone) */
    twice = 0;
  for (int i = 0; i < nout; i++)
    if (!strcmp(out[i].id, id))
      out[i--] = out[--nout];
}
void simkl_lists_hide(const char *id) {
  if (!id || !on())
    return;
  unsave(id);
  cJSON *it, *k = kept();
  int n = 0;
  cJSON_ArrayForEach(it, kept_items())
    if (cJSON_IsObject(it) && !js_bool(it, "hidden", 0) && !strcmp(js_str(it, "_id", ""), id)) {
      cJSON_AddBoolToObject(it, "hidden", 1);
      n++;
    }
  if (n) {
    store_set_node(SIMKL_LISTS_DATA, k);
    lib_invalidate();
  }
}
void simkl_lists_saved(const char *id, const char *type) {
  int movie = !strcmp(type, "movie");
  if (!on() || !imdb_ok(id) || (!movie && strcmp(type, "series")))
    return;
  unsave(id);
  if (nsaves == SAVES) {
    toast(T("Could not add it to Simkl"), 3500, NULL);
    return;
  }
  snprintf(saves[nsaves].id, sizeof saves[0].id, "%s", id);
  saves[nsaves].movie = movie;
  saves[nsaves].anime = lib_item_is_anime(lib_get(id));
  saves[nsaves++].owner = history_simkl_owner();
  savedAt = fmax(savedAt, app_now()); /* (a second try keeps its wait) */
}

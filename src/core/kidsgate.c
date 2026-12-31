/* What a Kids profile may see (see kidsgate.h). */
#include "core/kidsgate.h"
#include "core/app.h"
#include "core/i18n.h"
#include "core/json.h"
#include "core/kids.h"
#include "core/kidslock.h"
#include "core/videos.h"
#include "core/rating.h"
#include "core/store.h"
#include "core/tmdb.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define RECS 2048 /* titles remembered; the ones not met for longest make room */
#define PARALLEL 4 /* titles being asked about at once (each is two small requests) */
#define ASK_S 12 /* a title that does not answer by then holds nobody back */
#define LIST_S 20 /* nor does a list whose titles are slow: it goes with what is known */
/* a title nobody could be asked about: asked again after this, twice as long at each time in vain */
#define AGAIN_S 60
#define AGAIN_MAX_S 600
#define KEEP_YES (30L * 86400) /* a certificate is asked for again after a month, "none" after a week */
#define KEEP_NO (7L * 86400)
#define WANTS 192
#define WANT_ALL 1500 /* asked for by the lists made here in all: fewer than are remembered, so it comes to an end */

enum { NONE = -1, FAILED = -2 }; /* age: no certificate; no answer (never on disk) */
typedef struct {
  char id[16], year[5];
  char series;
  signed char age;
  long at;
  unsigned used;
  char title[100], poster[48], back[48];
} Rec;
static Rec *recs;
static int nrec, dirty;
static unsigned useN;
static short ixs[RECS * 2]; /* where a title is, by its hash: the index + 1 */
static double dirtyAt;
static char fileKey[40];

static struct {
  int on, limit, live, key;
} was; /* what the lists out there were made for */
static unsigned version = 1;

typedef struct {
  char id[16];
  int series, first; /* first: the title just opened */
} Want;
static Want wants[WANTS];
static int nwant, wantLost, wantN;
static struct {
  Want w;
  int wanted; /* a list made here waits for it (kg_now) */
  unsigned token;
  double until;
} fly[PARALLEL];
static unsigned tokenN;
static int newly; /* something wanted may be shown now: the lists are made again */
static unsigned told; /* bumps with every answer: a list is looked at again only then */
static double againAt;
static int silent, heard; /* questions with no answer since the last one that had one; whether any had */
static int misses; /* how often that came with nothing answered since */

typedef struct Job {
  ItemList *l;
  int enough, first;
  int (*rankOf)(void *ud); /* NULL: 0 */
  int rank;
  unsigned era, seen;
  double until; /* 0: not its turn yet */
  KgCb cb;
  void *ud;
  struct Job *next;
} Job;
static Job *jobs;
static unsigned era; /* moves when a Kids profile starts or ends: a list from before is not shown after */

/* ---- what is known ---- */
static int ok_id(const char *id) { /* an IMDb title, short enough to keep */
  size_t n = id ? strlen(id) : 0;
  return n > 2 && n < sizeof((Rec *)0)->id && !strncmp(id, "tt", 2) && strspn(id + 2, "0123456789") == n - 2;
}
static int kind(const char *type) { /* 1 a series, 0 a film, -1 anything else: never shown */
  return !type ? -1 : !strcmp(type, "series") ? 1 : !strcmp(type, "movie") ? 0 : -1;
}
static unsigned hash(const char *id, int series) {
  unsigned h = 2166136261u + (unsigned)series;
  for (; *id; id++)
    h = (h ^ (unsigned char)*id) * 16777619u;
  return h;
}
static void index_all(void) {
  memset(ixs, 0, sizeof ixs);
  for (int i = 0; i < nrec; i++) {
    unsigned h = hash(recs[i].id, recs[i].series) % (RECS * 2);
    while (ixs[h])
      h = (h + 1) % (RECS * 2);
    ixs[h] = (short)(i + 1);
  }
}
static Rec *find(const char *id, int series) {
  if (!recs)
    return NULL;
  for (unsigned h = hash(id, series) % (RECS * 2); ixs[h]; h = (h + 1) % (RECS * 2)) {
    Rec *r = &recs[ixs[h] - 1];
    if (r->series == series && !strcmp(r->id, id))
      return r;
  }
  return NULL;
}
static int fresh(const Rec *r) {
  long age = (long)time(NULL) - r->at;
  return r->age == FAILED ? age >= 0 && age < AGAIN_S : age > -86400 && age < (r->age == NONE ? KEEP_NO : KEEP_YES);
}
static int by_use(const void *a, const void *b) {
  unsigned x = ((const Rec *)a)->used, y = ((const Rec *)b)->used;
  return x < y ? -1 : x > y;
}
static Rec *slot(const char *id, int series) {
  Rec *r = find(id, series);
  if (r)
    return r;
  if (nrec == RECS) { /* a quarter goes at once, the ones not met for longest */
    qsort(recs, RECS, sizeof *recs, by_use);
    memmove(recs, recs + RECS / 4, (size_t)(RECS - RECS / 4) * sizeof *recs);
    nrec = RECS - RECS / 4;
    index_all();
  }
  r = &recs[nrec++];
  memset(r, 0, sizeof *r);
  snprintf(r->id, sizeof r->id, "%s", id);
  r->series = (char)series;
  unsigned h = hash(id, series) % (RECS * 2);
  while (ixs[h])
    h = (h + 1) % (RECS * 2);
  ixs[h] = (short)nrec;
  return r;
}
/* one line per title: "m tt123 <age> <asked at> <year or ->\t<poster>\t<backdrop>\t<title>" */
static void load(void) {
  nrec = 0;
  dirty = 0;
  useN = 0;
  memset(ixs, 0, sizeof ixs);
  if (!recs && !(recs = calloc(RECS, sizeof *recs)))
    return;
  /* the certificates are the app's country's, which goes by its language */
  snprintf(fileKey, sizeof fileKey, "kidsratings1:%.8s", i18n_lang());
  size_t len = 0;
  char *t = (char *)cache_read(fileKey, 0, &len), *save = NULL;
  if (!t)
    return;
  char *z = realloc(t, len + 1);
  if (!z) {
    free(t);
    return;
  }
  t = z;
  t[len] = 0;
  for (char *ln = strtok_r(t, "\n", &save); ln && nrec < RECS; ln = strtok_r(NULL, "\n", &save)) {
    char k = 0, id[16] = "", yr[8] = "";
    int age = NONE;
    long at = 0;
    char *f[3] = { NULL };
    for (int i = 0; i < 3 && (i ? f[i - 1] : ln); i++)
      if ((f[i] = strchr(i ? f[i - 1] : ln, '\t')))
        *f[i]++ = 0;
    if (!f[2] || sscanf(ln, "%c %15s %d %ld %7s", &k, id, &age, &at, yr) != 5 || !ok_id(id) || (k != 'm' && k != 's') ||
        age < NONE || age > 17 || find(id, k == 's'))
      continue;
    Rec *r = slot(id, k == 's');
    r->age = (signed char)age;
    r->at = at;
    r->used = ++useN;
    snprintf(r->year, sizeof r->year, "%.4s", *yr == '-' ? "" : yr);
    snprintf(r->poster, sizeof r->poster, "%s", f[0]);
    snprintf(r->back, sizeof r->back, "%s", f[1]);
    snprintf(r->title, sizeof r->title, "%s", f[2]);
  }
  free(t);
}
void kg_flush(void) {
  if (!dirty || !nrec || !fileKey[0])
    return;
  dirty = 0;
  size_t cap = (size_t)nrec * (sizeof(Rec) + 32), n = 0;
  char *t = malloc(cap);
  if (!t)
    return;
  qsort(recs, (size_t)nrec, sizeof *recs, by_use); /* (the order says which ones were met last) */
  index_all();
  for (int i = 0; i < nrec; i++) {
    const Rec *r = &recs[i];
    if (r->age != FAILED)
      n += (size_t)snprintf(t + n, cap - n, "%c %s %d %ld %s\t%s\t%s\t%s\n", r->series ? 's' : 'm', r->id, r->age,
                            r->at, r->year[0] ? r->year : "-", r->poster, r->back, r->title);
  }
  cache_write(fileKey, (unsigned char *)t, n);
  free(t);
}
static void clean(char *out, size_t cap, const char *s) { /* one line, no tabs; a character is not cut in two */
  size_t n = 0;
  for (; *s && n + 1 < cap; s++)
    out[n++] = (unsigned char)*s < ' ' ? ' ' : *s;
  if (*s)
    while (n && (out[n - 1] & 0x80)) {
      int lead = (out[n - 1] & 0xc0) == 0xc0;
      n--;
      if (lead)
        break;
    }
  out[n] = 0;
}

/* ---- the profile in use ---- */
static void follow(void) {
  static unsigned seen;
  int key = tmdb_has_key();
  if (seen == store_serial() && key == was.key)
    return;
  seen = store_serial();
  int on = device_kids_active(), limit = on ? device_kids_limit() : -1, live = on && device_kids_live();
  int turned = on != was.on;
  if (!turned && limit == was.limit && live == was.live && key == was.key)
    return;
  int shown = on || turned; /* (a key that comes or goes means nothing to the other profiles) */
  was.on = on;
  was.limit = limit;
  was.live = live;
  was.key = key;
  if (turned) {
    era++;
    nwant = wantLost = wantN = newly = misses = silent = heard = 0;
    memset(fly, 0, sizeof fly);
    if (on)
      load();
    else
      kg_flush();
  }
  if (shown) {
    version++;
    lib_invalidate();
  }
}
int kg_on(void) {
  follow();
  return was.on;
}
int kg_no_key(void) {
  return kg_on() && !was.key;
}
int kg_down(void) { /* (one title that fails among others that are answered is only that) */
  return kg_on() && was.key && silent >= (heard ? PARALLEL : 1);
}
void kg_again(void) {
  if (!kg_on())
    return;
  for (int i = 0; i < nrec; i++)
    if (recs[i].age == FAILED)
      recs[i].at = 0;
  silent = heard = misses = 0;
}
unsigned kg_version(void) {
  return version;
}
static int state(const char *type, const char *id, Rec **out) {
  *out = NULL;
  if (type && !strcmp(type, "tv"))
    return was.live && id && *id && !vid_id(id); /* (a video site's own is no channel, whatever type it is given) */
  int s = kind(type);
  if (s < 0 || !ok_id(id))
    return 0;
  Rec *r = find(id, s);
  if (!r || !fresh(r))
    return -1;
  r->used = ++useN;
  *out = r;
  if (r->age == FAILED)
    return -1;
  return r->age >= 0 && r->age <= was.limit && r->title[0];
}
int kg_state(const char *type, const char *id) {
  Rec *r;
  return !kg_on() ? 1 : state(type, id, &r);
}
int kg_known_name(const char *name) {
  if (!kg_on())
    return 1;
  for (int i = 0; i < nrec; i++)
    if (recs[i].age >= 0 && recs[i].age <= was.limit && !strcmp(recs[i].title, name))
      return 1;
  return 0;
}
int kg_video(const char *type, const char *id, const char *vid) {
  Rec *r;
  if (!kg_on())
    return 1;
  if (!type || !id || !vid || state(type, id, &r) != 1)
    return 0;
  Rating c;
  memset(&c, 0, sizeof c);
  if (r) {
    c.certified = 1;
    c.certifiedAge = r->age;
  }
  return kids_video_allowed(type, id, r ? &c : NULL, was.limit, was.live, type, id, vid);
}

/* ---- asking ---- */
static int flying(const char *id, int series, int wanted) {
  for (int i = 0; i < PARALLEL; i++)
    if (fly[i].token && fly[i].w.series == series && !strcmp(fly[i].w.id, id)) {
      fly[i].wanted |= wanted;
      return 1;
    }
  return 0;
}
static void answer(int i, const Rating *a) {
  Want w = fly[i].w;
  int wanted = fly[i].wanted;
  fly[i].token = 0;
  told++;
  if (a && a->answered) {
    silent = 0;
    heard = 1;
  } else
    silent++;
  Rec *r = recs ? slot(w.id, w.series) : NULL;
  if (!r)
    return;
  r->used = ++useN;
  long at = (long)time(NULL), keep = r->age == NONE ? KEEP_NO : KEEP_YES;
  if (!a || !a->answered) {
    int old = r->at > 0 && r->age != FAILED; /* one that is due holds until it can be asked about */
    if (r->age != FAILED || !againAt)
      againAt = app_now() + fmin(AGAIN_S * (double)(1 << misses), AGAIN_MAX_S);
    if (!old)
      r->age = FAILED;
    r->at = old ? at - keep + AGAIN_S : at;
    return;
  }
  misses = 0;
  r->at = at;
  r->age = a->certified && a->certifiedAge >= 0 && a->certifiedAge <= 17 ? (signed char)a->certifiedAge : NONE;
  clean(r->title, sizeof r->title, a->title);
  clean(r->year, sizeof r->year, a->year);
  r->poster[0] = r->back[0] = 0;
  if (a->poster[0] == '/' && strlen(a->poster) < sizeof r->poster)
    clean(r->poster, sizeof r->poster, a->poster);
  if (a->backdrop[0] == '/' && strlen(a->backdrop) < sizeof r->back)
    clean(r->back, sizeof r->back, a->backdrop);
  if (wanted && r->age >= 0 && r->age <= was.limit)
    newly = 1;
  if (!dirty)
    dirtyAt = app_now();
  dirty = 1;
}
static void on_rated(const Rating *a, void *ud) {
  unsigned t = (unsigned)(uintptr_t)ud;
  for (int i = 0; t && i < PARALLEL; i++)
    if (fly[i].token == t) {
      answer(i, a);
      return;
    }
}
static int ask(const char *id, int series, int wanted) { /* 0: no room for now */
  if (flying(id, series, wanted))
    return 1;
  for (int i = 0; i < PARALLEL; i++)
    if (!fly[i].token) {
      snprintf(fly[i].w.id, sizeof fly[i].w.id, "%s", id);
      fly[i].w.series = series;
      fly[i].wanted = wanted;
      if (!++tokenN)
        tokenN = 1;
      fly[i].token = tokenN;
      fly[i].until = app_now() + ASK_S;
      rating_get_local(series ? "series" : "movie", id, on_rated, (void *)(uintptr_t)tokenN);
      return 1;
    }
  return 0;
}
static void want(const char *type, const char *id, int first) {
  int s = kind(type);
  if (s < 0 || !ok_id(id) || !was.key || flying(id, s, 1))
    return;
  for (int i = 0; i < nwant; i++)
    if (wants[i].series == s && !strcmp(wants[i].id, id)) {
      if (!first || !i) {
        wants[i].first |= first;
        return;
      }
      memmove(&wants[i], &wants[i + 1], (size_t)(--nwant - i) * sizeof *wants);
      break;
    }
  if (nwant == WANTS) {
    wantLost = first || wantN < WANT_ALL; /* (the rest when the lists are made again) */
    if (!first)
      return;
    nwant--;
  }
  if (!first && ++wantN > WANT_ALL)
    return;
  int at = first ? 0 : nwant;
  memmove(&wants[at + 1], &wants[at], (size_t)(nwant - at) * sizeof *wants);
  nwant++;
  snprintf(wants[at].id, sizeof wants[at].id, "%s", id);
  wants[at].series = s;
  wants[at].first = first;
}
void kg_want(const char *type, const char *id) {
  Rec *r;
  if (kg_on() && state(type, id, &r) < 0 && !r)
    want(type, id, 1);
}

/* ---- the lists ---- */
static void dress(Item *it, const Rec *r) {
  if (!r)
    return; /* (a channel, as its playlist or addon has it) */
  snprintf(it->name, sizeof it->name, "%s", r->title);
  if (!it->cw)
    snprintf(it->metaLine, sizeof it->metaLine, "%s", r->year);
  it->poster[0] = it->background[0] = it->logo[0] = it->description[0] = it->epName[0] = 0;
  if (r->poster[0])
    snprintf(it->poster, sizeof it->poster, "https://image.tmdb.org/t/p/w342%s", r->poster);
  if (r->back[0])
    snprintf(it->background, sizeof it->background, "https://image.tmdb.org/t/p/w1280%s", r->back);
}
static void keep_allowed(ItemList *l, int upTo) {
  int n = 0;
  for (int i = 0; i < l->n && i < upTo; i++) {
    Rec *r;
    if (state(l->items[i].type, l->items[i].id, &r) != 1)
      continue;
    if (n != i)
      l->items[n] = l->items[i];
    dress(&l->items[n++], r);
  }
  if (upTo < l->n && l->total >= l->n)
    l->total = upTo;
  l->n = n;
}
/* how a list stands: 1 it can go (its first *upTo were looked at); else what it needs is asked for */
static int settled(Job *j, int *upTo) {
  int have = 0;
  for (int i = 0; i < j->l->n; i++) {
    Rec *r;
    int s = state(j->l->items[i].type, j->l->items[i].id, &r);
    if (s < 0 && !r && was.key) {
      *upTo = i;
      return 0;
    }
    have += s == 1;
    if (j->enough && have >= j->enough) {
      *upTo = i + 1;
      return 1;
    }
  }
  *upTo = j->l->n;
  return 1;
}
static void add_job(ItemList *l, int enough, KgCb cb, void *ud, int first, int (*rankOf)(void *ud)) {
  if (!l || !kg_on()) {
    cb(l, ud);
    return;
  }
  Job t = { .l = l, .enough = enough }, *j;
  int upTo;
  if (settled(&t, &upTo) || !(j = malloc(sizeof *j))) {
    keep_allowed(l, upTo);
    cb(l, ud);
    return;
  }
  *j =
      (Job){ .l = l, .enough = enough, .first = first, .rankOf = rankOf, .era = era, .seen = told, .cb = cb, .ud = ud };
  Job **at = &jobs;
  if (first)
    j->next = jobs;
  else
    while (*at)
      at = &(*at)->next;
  *at = j;
}
void kg_list(ItemList *l, int enough, KgCb cb, void *ud) {
  add_job(l, enough, cb, ud, 0, NULL);
}
void kg_list_by(ItemList *l, int enough, KgCb cb, void *ud, int (*rank)(void *ud)) {
  add_job(l, enough, cb, ud, 0, rank);
}
void kg_list_first(ItemList *l, int enough, KgCb cb, void *ud) {
  add_job(l, enough, cb, ud, 1, NULL);
}
void kg_search_new(void) {
  for (Job *j = jobs; j; j = j->next)
    if (j->first)
      j->era = era - 1;
}
int kg_item(Item *it) {
  Rec *r;
  if (!kg_on())
    return 1;
  int s = state(it->type, it->id, &r);
  if (s < 0 && !r)
    want(it->type, it->id, 0);
  if (s == 1)
    dress(it, r);
  return s == 1;
}
void kg_now(ItemList *l) {
  int n = 0;
  if (!l || !kg_on())
    return;
  for (int i = 0; i < l->n; i++)
    if (kg_item(&l->items[i])) {
      if (n != i)
        l->items[n] = l->items[i];
      n++;
    }
  l->n = n;
}
int kg_meta(cJSON *m, const char *type, const char *id) {
  Rec *r;
  if (!kg_on())
    return 1;
  if (state(type, id, &r) != 1)
    return 0;
  if (!r || !cJSON_IsObject(m))
    return 1;
  static const char *const GONE[] = { "name",           "poster", "background", "logo",   "trailers",
                                      "trailerStreams", "links",  "website",    "trailer" };
  for (size_t i = 0; i < sizeof GONE / sizeof *GONE; i++)
    cJSON_DeleteItemFromObjectCaseSensitive(m, GONE[i]);
  Item it;
  memset(&it, 0, sizeof it);
  dress(&it, r);
  cJSON_AddStringToObject(m, "name", it.name);
  if (it.poster[0])
    cJSON_AddStringToObject(m, "poster", it.poster);
  if (it.background[0])
    cJSON_AddStringToObject(m, "background", it.background);
  /* only its own episodes, by their usual names: any other would not play */
  cJSON *vs = (cJSON *)js_arr(m, "videos");
  for (cJSON *v = vs ? vs->child : NULL, *next; v; v = next) {
    next = v->next;
    cJSON_DeleteItemFromObjectCaseSensitive(v, "streams");
    if (!kg_video(type, id, js_str(v, "id", "")))
      cJSON_Delete(cJSON_DetachItemViaPointer(vs, v));
  }
  return 1;
}

static void hand_over(Job **at, int upTo) {
  Job *j = *at;
  *at = j->next;
  if (j->era != era)
    j->l->n = j->l->total = 0; /* made for another profile: whoever waits is told, with nothing in it */
  else
    keep_allowed(j->l, upTo);
  j->cb(j->l, j->ud);
  free(j);
}
/* every list's place in the line is asked for again: the page on screen changes, and what is in focus on it */
static void rank_all(void) {
  for (Job *j = jobs; j; j = j->next)
    j->rank = j->rankOf ? j->rankOf(j->ud) : 0;
}
/* the list served after this one (NULL: the first): the lowest rank, and of the same one the first that came */
static Job *next_job(const Job *after) {
  Job *best = NULL;
  int past = 0;
  for (Job *j = jobs; j; j = j->next) {
    if (j == after)
      past = 1;
    else if ((!after || j->rank > after->rank || (j->rank == after->rank && past)) && (!best || j->rank < best->rank))
      best = j;
  }
  return best;
}
void kg_tick(void) {
  int on = kg_on(), upTo = 0;
  double now = app_now();
  for (int i = 0; on && i < PARALLEL; i++)
    if (fly[i].token && now > fly[i].until)
      answer(i, NULL);
  /* the lists that can go; the first in line has a time limit */
  rank_all();
  Job *front = next_job(NULL);
  for (Job **at = &jobs; *at;) {
    Job *j = *at;
    if (j->rank < 0)
      j->era = era - 1; /* (its page was left or made again) */
    if (j != front)
      j->until = 0;
    else if (!j->until)
      j->until = now + LIST_S;
    int late = j->until && now > j->until;
    if (j->era == era && !late && (j->seen == told || !settled(j, &upTo))) {
      j->seen = told;
      at = &j->next;
      continue;
    }
    hand_over(at, late ? j->l->n : upTo);
    at = &jobs; /* (whoever took it may have asked for more) */
    rank_all();
    front = next_job(NULL);
  }
  if (!kg_on())
    return;
  /* what a screen asked for by itself goes first, then the lists in their order. A long My List leaves them half of the
     room: the rows would run out of time behind it */
  int used = 0;
  for (int i = 0; i < PARALLEL; i++)
    used += fly[i].token && fly[i].wanted;
  while (nwant && (!jobs || wants[0].first || used < PARALLEL / 2) && ask(wants[0].id, wants[0].series, 1)) {
    memmove(wants, wants + 1, (size_t)--nwant * sizeof *wants);
    used++;
  }
  int room = 0;
  for (int i = 0; i < PARALLEL; i++)
    room += !fly[i].token;
  for (Job *j = next_job(NULL); j && room > 0 && was.key; j = next_job(j)) {
    int have = 0;
    for (int i = 0; i < j->l->n && room > 0 && !(j->enough && have >= j->enough); i++) {
      const Item *it = &j->l->items[i];
      Rec *r;
      int s = state(it->type, it->id, &r);
      have += s == 1;
      if (s < 0 && !r && !flying(it->id, kind(it->type), 0))
        room -= ask(it->id, kind(it->type), 0);
    }
  }
  int out = 0;
  for (int i = 0; i < PARALLEL; i++)
    out |= fly[i].token && fly[i].wanted;
  /* the lists made here (kg_now) are made again once what they wanted is known; with no answer (no network), once more
     a minute later */
  if (((newly || wantLost) && !nwant && !out) || (againAt && now > againAt)) {
    if (againAt && now > againAt) {
      againAt = 0;
      misses += misses < 4; /* (longer each time, until one is answered) */
    } else
      newly = wantLost = 0;
    version++;
    lib_invalidate();
  }
  if (dirty && now > dirtyAt + 10)
    kg_flush();
}

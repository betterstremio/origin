#include "core/scores.h"
#include "core/httpd.h"
#include "core/json.h"
#include "core/net.h"
#include "core/store.h"
#include "cJSON.h"
#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ---- the sources ---- */
static const struct {
  const char *id, *name, *mdb; /* id: in the store; mdb: MDBList's word for it */
  int most; /* the most it gives; 100 with pct shows a "%" */
  int pct;
} SRC[SC_N] = {
  { "trakt", "Trakt", "trakt", 100, 1 },
  { "tmdb", "TMDB", "tmdb", 10, 0 },
  { "imdb", "IMDb", "imdb", 10, 0 },
  { "rt", "Rotten Tomatoes", "tomatoes", 100, 1 },
  { "popcorn", "Popcornmeter", "popcorn", 100, 1 },
  { "mc", "Metacritic", "metacritic", 100, 0 },
  { "mcusers", "Metacritic users", "metacriticuser", 10, 0 },
  { "letterboxd", "Letterboxd", "letterboxd", 5, 0 },
  { "ebert", "Roger Ebert", "rogerebert", 4, 0 },
  { "mal", "MyAnimeList", "myanimelist", 10, 0 },
};
const char *score_name(int src) {
  return SRC[src].name;
}
float score_share(const char *name, const char *val) {
  float k = (float)atof(val);
  int i = 0;
  while (i < SC_N && strcmp(SRC[i].name, name))
    i++;
  k /= i < SC_N ? (float)SRC[i].most : 10;
  return k < 0 ? 0 : k > 1 ? 1 : k;
}

/* ---- the viewer's choice ---- */
#define ORDER_KEY "scoreOrder" /* "imdb,rt,…": those it does not name come after, in the usual order */
#define OFF_KEY "scoreOff" /* the same kind of list */
static unsigned gen;
unsigned scores_gen(void) {
  return gen;
}
static int src_of(const char *s, size_t n) {
  for (int i = 0; i < SC_N; i++)
    if (strlen(SRC[i].id) == n && !strncmp(SRC[i].id, s, n))
      return i;
  return -1;
}
/* the sources a list names, each once; how many */
static int list_read(const char *s, int out[SC_N]) {
  int n = 0;
  while (*s) {
    size_t l = strcspn(s, ",");
    int k = src_of(s, l), i = 0;
    while (i < n && out[i] != k)
      i++;
    if (k >= 0 && i == n)
      out[n++] = k;
    s += l + (s[l] == ',');
  }
  return n;
}
static void list_write(const char *key, const int *l, int n) {
  char b[160];
  size_t o = 0;
  b[0] = 0;
  for (int i = 0; i < n; i++)
    o += (size_t)snprintf(b + o, sizeof b - o, "%s%s", i ? "," : "", SRC[l[i]].id);
  store_set(key, b);
  gen++;
}
void scores_order(int out[SC_N]) {
  int n = list_read(store_get(ORDER_KEY, ""), out);
  for (int k = 0; k < SC_N; k++) {
    int i = 0;
    while (i < n && out[i] != k)
      i++;
    if (i == n)
      out[n++] = k;
  }
}
void scores_order_set(const int *l) {
  list_write(ORDER_KEY, l, l ? SC_N : 0);
}
int scores_on(int src) {
  int l[SC_N], n = list_read(store_get(OFF_KEY, ""), l);
  while (n > 0 && l[n - 1] != src)
    n--;
  return !n;
}
void scores_on_set(int src, int on) {
  int l[SC_N], n = 0;
  for (int i = 0; i < SC_N; i++)
    if (i == src ? !on : !scores_on(i))
      l[n++] = i;
  list_write(OFF_KEY, l, n);
}

/* ---- MDBList: the key (as the Trakt id is kept: core/trakt.c) ---- */
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static char key[104], keyPath[1200], phoneKey[104];
static unsigned keyGen, phoneGen, seenGen; /* phone*: a key saved from the page (server thread) */
static int inited;
static const char *base(void) {
  const char *b = getenv("SB_MDBLIST"); /* tests only */
  return b && *b ? b : "https://api.mdblist.com";
}
static int key_clean(const char *in, char *out, size_t cap) {
  size_t n = 0;
  for (; *in; in++) {
    if (isspace((unsigned char)*in))
      continue;
    if (n + 1 >= cap || !(isalnum((unsigned char)*in) || *in == '-' || *in == '_'))
      return 0;
    out[n++] = *in;
  }
  out[n] = 0;
  return n >= 12;
}
/* the page's Save (server thread): 1 kept, 0 refused, -1 MDBList did not answer, -2 it could not be written */
static int key_from_phone(const char *raw) {
  char k[sizeof key], url[400];
  if (!key_clean(raw, k, sizeof k))
    return 0;
  snprintf(url, sizeof url, "%s/user?apikey=%s", base(), k);
  size_t len = 0;
  int st = 0;
  free(net_fetch_sync_hdr(url, NULL, &len, &st, 12000));
  if (st == 401 || st == 403)
    return 0;
  if (st != 200)
    return -1;
  if (!store_write_atomic(keyPath, k, strlen(k)))
    return -2;
  pthread_mutex_lock(&mu);
  snprintf(phoneKey, sizeof phoneKey, "%s", k);
  phoneGen++;
  pthread_mutex_unlock(&mu);
  return 1;
}
static void key_look(void) {
  if (!inited) {
    inited = 1;
    snprintf(keyPath, sizeof keyPath, "%s/mdblist.key", store_data_dir());
    FILE *f = fopen(keyPath, "rb");
    if (f) {
      char t[200];
      size_t n = fread(t, 1, sizeof t - 1, f);
      t[n] = 0;
      fclose(f);
      if (!key_clean(t, key, sizeof key))
        key[0] = 0;
    }
    httpd_set_mdblist_handler(key_from_phone);
  }
  pthread_mutex_lock(&mu);
  if (phoneGen != seenGen) {
    seenGen = phoneGen;
    snprintf(key, sizeof key, "%s", phoneKey);
    keyGen++;
  }
  pthread_mutex_unlock(&mu);
}
int mdblist_has_key(void) {
  key_look();
  return key[0] != 0;
}
void mdblist_key_clear(void) {
  key_look();
  remove(keyPath);
  key[0] = 0;
  keyGen++;
}
unsigned mdblist_generation(void) {
  key_look();
  return keyGen;
}

/* ---- a title ---- */
#define KEEP_AGE (2L * 86400L)
typedef struct {
  ScoresCb cb;
  void *ud;
  char key[96];
  unsigned gen; /* the MDBList key it went with */
} Ask;
/* kept as a line each: the source's id, its score, its votes */
static int kept_read(const char *k, long age, Scores *s) {
  size_t n = 0;
  char *t = (char *)cache_read(k, age, &n), *p = t;
  memset(s, 0, sizeof *s);
  if (!t)
    return 0;
  while (*p) {
    char id[16], v[8];
    int votes = 0;
    if (sscanf(p, "%15s %7s %d", id, v, &votes) == 3) {
      int i = src_of(id, strlen(id));
      if (i >= 0) {
        snprintf(s->val[i], sizeof s->val[i], "%s", v);
        s->votes[i] = votes;
      }
    }
    p += strcspn(p, "\n");
    p += *p == '\n';
  }
  free(t);
  return 1;
}
static void kept_write(const char *k, const Scores *s) {
  char b[SC_N * 48];
  size_t o = (size_t)snprintf(b, sizeof b, "\n");
  for (int i = 0; i < SC_N; i++)
    if (s->val[i][0])
      o += (size_t)snprintf(b + o, sizeof b - o, "%s %s %d\n", SRC[i].id, s->val[i], s->votes[i]);
  cache_write(k, (const unsigned char *)b, o);
}
/* "value" is the source's own scale and "score" the same out of 100; TMDB's value is out of 100 too */
static void scores_in(const cJSON *j, Scores *s) {
  const cJSON *r;
  memset(s, 0, sizeof *s);
  cJSON_ArrayForEach(r, js_arr(j, "ratings")) {
    const char *nm = js_str(r, "source", "");
    double v = js_num(r, "value", 0), of100 = js_num(r, "score", 0);
    for (int i = 0; i < SC_N; i++) {
      if (strcmp(SRC[i].mdb, nm))
        continue;
      if (v <= 0 || v > SRC[i].most)
        v = (of100 > 0 ? of100 : v) * SRC[i].most / 100;
      if (v <= 0 || v > SRC[i].most)
        break;
      snprintf(s->val[i], sizeof s->val[i], SRC[i].most == 100 ? "%.0f%s" : "%.1f%s", v, SRC[i].pct ? "%" : "");
      s->votes[i] = (int)js_num(r, "votes", 0);
      break;
    }
  }
}
static time_t pausedTo;
static unsigned pausedGen;
static int paused(void) { /* (another key has titles of its own) */
  return pausedGen == keyGen && time(NULL) < pausedTo;
}
static int unheard; /* the last answer was none: no connection, or the service's own trouble */
static void on_title(int st, const unsigned char *b, size_t len, void *ud) {
  Ask *a = ud;
  Scores s;
  int ok = 0;
  (void)len;
  unheard = st <= 0 || st == 408 || st == 429 || st >= 500;
  if (st == 200) {
    cJSON *j = net_json(b);
    unheard = !j; /* (the sign-in page of a hotel's network) */
    if ((ok = js_arr(j, "ratings") != NULL)) {
      scores_in(j, &s);
      kept_write(a->key, &s);
    }
    net_json_free(j);
  } else if (st != -1) {
    fprintf(stderr, "[mdblist] status %d\n", st);
    if (st == 429) { /* (the day's titles are used up, or too many at once) */
      pausedTo = time(NULL) + 600;
      pausedGen = a->gen;
    }
  }
  if (!ok)
    ok = kept_read(a->key, 0, &s); /* the ones of another day, if there are any */
  a->cb(ok ? &s : NULL, a->ud);
  free(a);
}
int mdblist_ask(const char *type, const char *id, ScoresCb cb, void *ud) {
  int tv = !strcmp(type, "series"), tm = !strncmp(id, "tmdb:", 5);
  const char *n = tm ? id + 5 : id;
  char k[96], url[400];
  Scores s;
  if (!mdblist_has_key() || (!tv && strcmp(type, "movie")) || strlen(n) > 24 || (!tm && strncmp(id, "tt", 2)) ||
      !n[tm ? 0 : 2] || n[(tm ? 0 : 2) + strspn(n + (tm ? 0 : 2), "0123456789")])
    return 0;
  snprintf(k, sizeof k, "mdb:%s:%s", tv ? "show" : "movie", id);
  if (kept_read(k, KEEP_AGE, &s)) {
    cb(&s, ud);
    return 1;
  }
  Ask *a = paused() ? NULL : malloc(sizeof *a);
  if (a) {
    a->cb = cb;
    a->ud = ud;
    a->gen = keyGen;
    snprintf(a->key, sizeof a->key, "%s", k);
    snprintf(url, sizeof url, "%s/%s/%s/%s/?apikey=%s", base(), tm ? "tmdb" : "imdb", tv ? "show" : "movie", n, key);
    if (net_get(url, on_title, a))
      return 1;
    free(a);
  }
  if (!kept_read(k, 0, &s))
    return 0;
  cb(&s, ud);
  return 1;
}
static struct {
  char key[96];
  unsigned gen;
  int have;
  time_t again; /* nobody answered: asked again after this (0: not needed) */
  Scores s;
} page;
static void on_page(const Scores *s, void *ud) {
  if (!strcmp(page.key, ud)) {
    if (s)
      page.s = *s;
    page.have = s != NULL;
    page.again = s || !unheard ? 0 : time(NULL) + 60; /* (a title it does not know, a key it refuses: that is all) */
  }
  free(ud);
}
const Scores *mdblist_get(const char *type, const char *id) {
  char k[sizeof page.key];
  snprintf(k, sizeof k, "%s|%s", type, id);
  if (strcmp(k, page.key) || page.gen != mdblist_generation() || (page.again && time(NULL) >= page.again)) {
    snprintf(page.key, sizeof page.key, "%s", k);
    page.gen = mdblist_generation();
    page.have = 0;
    page.again = 0;
    char *ud = strdup(k);
    if (ud && !mdblist_ask(type, id, on_page, ud)) {
      if (paused())
        page.again = pausedTo;
      free(ud);
    }
  }
  return page.have ? &page.s : NULL;
}

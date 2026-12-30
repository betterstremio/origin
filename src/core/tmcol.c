#include "core/tmcol.h"
#include "core/json.h"
#include "core/net.h"
#include "core/tmdb.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define IMG_P "https://image.tmdb.org/t/p/w342"
#define PREFIX "tmcol:"

int tmcol_is(const Item *it) { /* (by its id too: an addon's own title may say "collection" as its type) */
  return it && !strcmp(it->type, "collection") && !strncmp(it->id, PREFIX, strlen(PREFIX));
}
int tmcol_tmdb_id(const Item *it) {
  if (!tmcol_is(it))
    return 0;
  const char *d = it->id + strlen(PREFIX);
  return *d && strspn(d, "0123456789") == strlen(d) ? atoi(d) : 0;
}
static void enc(const char *s, char *out, size_t cap) {
  size_t o = 0;
  for (; *s && o + 4 < cap; s++) {
    unsigned char c = (unsigned char)*s;
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.')
      out[o++] = (char)c;
    else
      o += (size_t)snprintf(out + o, cap - o, "%%%02X", c);
  }
  out[o] = 0;
}
static void poster_url(const char *path, char *out, size_t cap) {
  if (path && path[0] == '/')
    snprintf(out, cap, IMG_P "%s", path);
  else
    out[0] = 0;
}
/* a language code TMDB takes (the app's, "pt-BR" too); anything else asks in English */
static void lang_arg(const char *lang, char *out, size_t cap) {
  size_t n = 0;
  while (lang && lang[n] &&
         (lang[n] == '-' || (lang[n] >= 'a' && lang[n] <= 'z') || (lang[n] >= 'A' && lang[n] <= 'Z')))
    n++;
  if (!lang || !n || lang[n] || n > 8)
    snprintf(out, cap, "en");
  else
    snprintf(out, cap, "%s", lang);
}

typedef struct {
  TmcolCb cb;
  void *ud;
} SearchReq;
static void on_search(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len;
  SearchReq *r = ud;
  if (st == -1) {
    free(r);
    return;
  }
  cJSON *j = st == 200 ? net_json(body) : NULL;
  ItemList *l = NULL;
  const cJSON *res = js_arr(j, "results");
  if (res) {
    l = calloc(1, sizeof *l);
    if (l)
      l->items = calloc(TMCOL_MAX_CARDS, sizeof(Item));
    if (l && !l->items) {
      free(l);
      l = NULL;
    }
  }
  const cJSON *c;
  cJSON_ArrayForEach(c, res) {
    if (!l || l->n >= TMCOL_MAX_CARDS)
      break;
    int id = (int)js_num(c, "id", 0);
    const char *name = js_str(c, "name", "");
    if (id <= 0 || !*name)
      continue;
    Item *it = &l->items[l->n++];
    snprintf(it->id, sizeof it->id, PREFIX "%d", id);
    snprintf(it->type, sizeof it->type, "collection");
    snprintf(it->name, sizeof it->name, "%s", name);
    poster_url(js_str(c, "poster_path", ""), it->poster, sizeof it->poster);
    snprintf(it->description, sizeof it->description, "%s", js_str(c, "overview", ""));
  }
  if (l)
    l->total = l->n;
  net_json_free(j);
  r->cb(l, r->ud);
  free(r);
}
unsigned tmcol_search(const char *query, const char *lang, TmcolCb cb, void *ud) {
  char q[160], lg[16], path[300];
  enc(query ? query : "", q, sizeof q);
  lang_arg(lang, lg, sizeof lg);
  snprintf(path, sizeof path, "/search/collection?query=%s&language=%s&include_adult=false", q, lg);
  SearchReq *r = malloc(sizeof *r);
  if (!r)
    return 0;
  r->cb = cb;
  r->ud = ud;
  unsigned id = tmdb_request(path, on_search, r);
  if (!id)
    free(r);
  return id;
}

typedef struct {
  int id;
  char title[256], date[16], poster[64], imdb[16];
  int missed; /* its id got no answer */
} Film;
typedef struct {
  TmcolCb cb;
  void *ud;
  Film f[TMCOL_MAX_FILMS];
  int n, pending, again;
} OpenReq;
static void ask_ids(OpenReq *o);
static void finish(OpenReq *o) {
  int missed = 0, have = 0;
  for (int i = 0; i < o->n; i++) {
    missed += o->f[i].missed;
    have += o->f[i].imdb[0] != 0;
  }
  if (missed && !o->again) { /* all are asked at once: TMDB may turn some away. Those once more */
    o->again = 1;
    ask_ids(o);
    return;
  }
  if (missed && !have) { /* no answer at all is no empty collection */
    o->cb(NULL, o->ud);
    free(o);
    return;
  }
  ItemList *l = calloc(1, sizeof *l);
  if (l)
    l->items = calloc(o->n ? (size_t)o->n : 1, sizeof(Item));
  if (l && !l->items) {
    free(l);
    l = NULL;
  }
  for (int i = 0; l && i < o->n; i++) {
    const Film *f = &o->f[i];
    if (!f->imdb[0])
      continue; /* no IMDb id: no title page to open */
    Item *it = &l->items[l->n++];
    snprintf(it->id, sizeof it->id, "%s", f->imdb);
    snprintf(it->type, sizeof it->type, "movie");
    snprintf(it->name, sizeof it->name, "%s", f->title);
    poster_url(f->poster, it->poster, sizeof it->poster);
    snprintf(it->metaLine, sizeof it->metaLine, "%.4s", f->date);
  }
  if (l)
    l->total = l->n;
  o->cb(l, o->ud);
  free(o);
}
typedef struct {
  OpenReq *o;
  int i;
} IdReq;
static void on_ids(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len;
  IdReq *q = ud;
  OpenReq *o = q->o;
  int i = q->i;
  free(q);
  cJSON *j = st == 200 ? net_json(body) : NULL;
  o->f[i].missed = !cJSON_IsObject(j) && st != 404 && st != -1;
  const char *im = js_str(j, "imdb_id", "");
  if (im[0] == 't' && im[1] == 't' && strlen(im) < sizeof o->f[i].imdb)
    snprintf(o->f[i].imdb, sizeof o->f[i].imdb, "%s", im);
  net_json_free(j);
  if (--o->pending == 0)
    finish(o);
}
/* each film's IMDb id; the second time only of those that got no answer */
static void ask_ids(OpenReq *o) {
  int n = o->n, again = o->again;
  o->pending = n + 1; /* the extra one is this loop's: an answer that comes at once must not end it early */
  for (int i = 0; i < n; i++) {
    if (again && !o->f[i].missed) {
      o->pending--;
      continue;
    }
    IdReq *q = malloc(sizeof *q);
    char path[48];
    snprintf(path, sizeof path, "/movie/%d/external_ids", o->f[i].id);
    if (q) {
      q->o = o;
      q->i = i;
      if (tmdb_request(path, on_ids, q))
        continue;
      free(q);
    }
    o->pending--; /* not asked: this film stays without an id */
  }
  if (--o->pending == 0)
    finish(o);
}
/* release order; a film with no date yet (announced) goes last, in TMDB's own order */
static int by_date(const void *a, const void *b) {
  const Film *x = a, *y = b;
  if (!x->date[0] != !y->date[0])
    return x->date[0] ? -1 : 1;
  return strcmp(x->date, y->date);
}
static void on_collection(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len;
  OpenReq *o = ud;
  if (st == -1) {
    free(o);
    return;
  }
  cJSON *j = st == 200 ? net_json(body) : NULL;
  const cJSON *parts = js_arr(j, "parts"), *p;
  cJSON_ArrayForEach(p, parts) {
    int id = (int)js_num(p, "id", 0);
    if (id <= 0)
      continue;
    Film f;
    memset(&f, 0, sizeof f);
    f.id = id;
    snprintf(f.title, sizeof f.title, "%s", js_str(p, "title", ""));
    snprintf(f.date, sizeof f.date, "%s", js_str(p, "release_date", ""));
    snprintf(f.poster, sizeof f.poster, "%s", js_str(p, "poster_path", ""));
    if (o->n < TMCOL_MAX_FILMS) {
      o->f[o->n++] = f;
      continue;
    }
    /* full: the latest one kept (of those, TMDB's last) goes if this one came out before it, so the page keeps the
       earliest films whatever order TMDB lists them in; the others keep TMDB's order */
    int w = 0;
    for (int i = 1; i < o->n; i++)
      if (by_date(&o->f[i], &o->f[w]) >= 0)
        w = i;
    if (by_date(&f, &o->f[w]) < 0) {
      memmove(&o->f[w], &o->f[w + 1], (size_t)(o->n - 1 - w) * sizeof *o->f);
      o->f[o->n - 1] = f;
    }
  }
  int answered = j != NULL;
  net_json_free(j);
  if (!answered || !o->n) {
    o->cb(NULL, o->ud);
    free(o);
    return;
  }
  /* the stable order for equal dates: TMDB's */
  for (int i = 1; i < o->n; i++) {
    Film t = o->f[i];
    int k = i;
    while (k > 0 && by_date(&o->f[k - 1], &t) > 0) {
      o->f[k] = o->f[k - 1];
      k--;
    }
    o->f[k] = t;
  }
  ask_ids(o);
}
void tmcol_open(int tmdbId, const char *lang, TmcolCb cb, void *ud) {
  char lg[16], path[64];
  lang_arg(lang, lg, sizeof lg);
  snprintf(path, sizeof path, "/collection/%d?language=%s", tmdbId, lg);
  OpenReq *o = calloc(1, sizeof *o);
  if (!o) {
    cb(NULL, ud);
    return;
  }
  o->cb = cb;
  o->ud = ud;
  if (tmdbId <= 0 || !tmdb_request(path, on_collection, o)) {
    free(o);
    cb(NULL, ud);
  }
}

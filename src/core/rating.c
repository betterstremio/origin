#include "core/rating.h"
#include "core/tmdb.h"
#include "core/net.h"
#include "core/i18n.h"
#include "core/json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>

/* the country whose rating is shown, by the app's language; films without a key: which Wikidata rating */
static const char *RATE_CC[][2] = { { "en", "US" }, { "de", "DE" }, { "fr", "FR" }, { "es", "ES" },
                                    { "it", "IT" }, { "nl", "NL" }, { "pl", "PL" }, { "pt", "BR" },
                                    { "ru", "RU" }, { "tr", "TR" }, { "ar", "AE" } };
static const char *RATE_WD[][2] = { { "de", "P1981" },
                                    { "fr", "P2758" },
                                    { "pt", "P3216" } }; /* FSK, CNC, ClassInd; MPA (P1657) otherwise */
#define KEEP 120

typedef struct {
  char k[40];
  Rating r;
} Kept;
static Kept kept[KEEP];
static int keptN, keptNext;
typedef struct {
  char type[8], id[24], lang[4], cc[4], k[40], title[128], poster[64], backdrop[64], year[8];
  int adult, answered;
  int local; /* TMDB only: no Wikidata fallback, and a miss is not kept */
  RatingCb cb;
  void *ud;
} Ask;

static void keep(const char *k, const Rating *r) {
  for (int i = 0; i < keptN; i++)
    if (!strcmp(kept[i].k, k)) {
      kept[i].r = *r;
      return;
    }
  Kept *e = &kept[keptNext];
  keptNext = (keptNext + 1) % KEEP;
  if (keptN < KEEP)
    keptN++;
  snprintf(e->k, sizeof e->k, "%s", k);
  e->r = *r;
}
/* what the search told of the title, beside its rating */
static void give(Rating *r, const Ask *a) {
  snprintf(r->title, sizeof r->title, "%s", a->title);
  snprintf(r->poster, sizeof r->poster, "%s", a->poster);
  snprintf(r->backdrop, sizeof r->backdrop, "%s", a->backdrop);
  snprintf(r->year, sizeof r->year, "%s", a->year);
  r->answered = a->answered;
  if (a->adult)
    r->certified = r->certifiedAge = 0;
}
static void done(Ask *a, const Rating *r) {
  Rating z;
  if (!r) {
    memset(&z, 0, sizeof z);
    r = &z;
  }
  Rating titled = *r;
  give(&titled, a);
  if (titled.certified || a->answered) /* (nobody answered: the next one to ask may have more luck) */
    keep(a->k, &titled);
  a->cb(&titled, a->ud);
  free(a);
}
static void on_wiki(int st, const unsigned char *body, size_t len, void *ud) {
  Ask *a = ud;
  Rating r;
  memset(&r, 0, sizeof r);
  cJSON *j = st == 200 ? net_json(body) : NULL;
  const cJSON *b0 = cJSON_GetArrayItem(js_arr(js_obj(j, "results"), "bindings"), 0);
  snprintf(r.rating, sizeof r.rating, "%s", js_str(js_obj(b0, "l"), "value", ""));
  net_json_free(j);
  const char *l = r.rating;
  if (strcasestr(l, "no age restriction") || strcasestr(l, "tous publics") || !strcasecmp(l, "L") ||
      !strcasecmp(l, "AL"))
    snprintf(r.rating, sizeof r.rating, "ALL");
  if (st == -1) {
    free(a);
    return;
  }
  done(a, &r);
}
static void wiki(Ask *a) {
  if (a->local) {
    /* Nothing is kept: the same title asked for the player's notice later must still get its Wikidata answer */
    Rating none;
    memset(&none, 0, sizeof none);
    give(&none, a);
    a->cb(&none, a->ud);
    free(a);
    return;
  }
  if (strcmp(a->type, "movie")) {
    done(a, NULL);
    return;
  }
  const char *prop = "P1657";
  for (size_t i = 0; i < sizeof RATE_WD / sizeof RATE_WD[0]; i++)
    if (!strcmp(RATE_WD[i][0], a->lang))
      prop = RATE_WD[i][1];
  char sp[512], enc[1600], url[1800];
  static const char *H = "0123456789ABCDEF";
  snprintf(
      sp, sizeof sp,
      "SELECT ?l WHERE { ?f wdt:P345 \"%s\" . ?f wdt:%s ?v . ?v rdfs:label ?l . FILTER(LANG(?l) = \"en\") } LIMIT 1",
      a->id, prop);
  size_t o = 0;
  for (const unsigned char *s = (const unsigned char *)sp; *s && o + 4 < sizeof enc; s++) {
    if (isalnum(*s) || *s == '-' || *s == '_' || *s == '.' || *s == '~')
      enc[o++] = (char)*s;
    else {
      enc[o++] = '%';
      enc[o++] = H[*s >> 4];
      enc[o++] = H[*s & 15];
    }
  }
  enc[o] = 0;
  snprintf(url, sizeof url, "https://query.wikidata.org/sparql?format=json&query=%s", enc);
  net_get(url, on_wiki, a);
}
static void fill(Rating *r, const char *rating, const cJSON *descs) {
  memset(r, 0, sizeof *r);
  snprintf(r->rating, sizeof r->rating, "%s", rating);
  const cJSON *d;
  cJSON_ArrayForEach(d, descs)
    if (cJSON_IsString(d) && r->ndesc < 4)
      snprintf(r->desc[r->ndesc++], sizeof r->desc[0], "%s", d->valuestring);
}
/* the entry for the country (the last one listed for it), else the US one */
static void pick(const cJSON *list, const char *cc, const cJSON **a, const cJSON **us) {
  const cJSON *x;
  *a = *us = NULL;
  cJSON_ArrayForEach(x, list) {
    const char *c = js_str(x, "iso_3166_1", "");
    if (!strcmp(c, cc))
      *a = x;
    if (!strcmp(c, "US"))
      *us = x;
  }
}
/* The certificates a country uses for a kind of title that Kids mode accepts, with the age each one means, spelled as
   TMDB's certification lists (/certification/movie/list and /tv/list) spell them. Anything else (a code from another
   country, one this table does not know, a "1+" nobody uses) is not a certificate. Adult and ambiguous codes are left
   out on purpose (NR, Italy's BA, the 18s); an "A" suffix (Turkey's 6A) is read as its number, the stricter reading */
static int certificate_age(const char *cc, const char *kind, const char *code) {
  static const struct {
    const char *cc, *kind, *code; /* kind: "movie", "series", or "*" for both */
    int age;
  } C[] = {
    /* clang-format off */
    { "US", "movie", "G", 0 },        { "US", "movie", "PG", 7 },      { "US", "movie", "PG-13", 13 },
    { "US", "series", "TV-Y", 0 },    { "US", "series", "TV-G", 0 },   { "US", "series", "TV-Y7", 7 },
    { "US", "series", "TV-Y7-FV", 7 }, { "US", "series", "TV-PG", 7 }, { "US", "series", "TV-14", 14 },
    { "DE", "*", "0", 0 },            { "DE", "*", "6", 6 },           { "DE", "*", "12", 12 },
    { "DE", "*", "16", 16 },
    { "FR", "movie", "TP", 0 },       { "FR", "movie", "U", 0 },       { "FR", "*", "10", 10 },
    { "FR", "*", "12", 12 },          { "FR", "*", "16", 16 },
    { "ES", "movie", "A", 0 },        { "ES", "movie", "Ai", 0 },      { "ES", "movie", "APTA", 0 },
    { "ES", "movie", "7i", 7 },       { "ES", "series", "ERI", 0 },    { "ES", "*", "TP", 0 },
    { "ES", "*", "7", 7 },            { "ES", "series", "10", 10 },    { "ES", "*", "12", 12 },
    { "ES", "series", "13", 13 },     { "ES", "*", "16", 16 },
    { "IT", "*", "T", 0 },            { "IT", "movie", "6+", 6 },      { "IT", "movie", "14+", 14 },
    { "IT", "series", "VM12", 12 },   { "IT", "series", "VM14", 14 },
    { "NL", "*", "AL", 0 },           { "NL", "*", "6", 6 },           { "NL", "*", "9", 9 },
    { "NL", "*", "12", 12 },          { "NL", "*", "14", 14 },         { "NL", "*", "16", 16 },
    { "PL", "*", "0", 0 },            { "PL", "*", "b.o.", 0 },        { "PL", "*", "7", 7 },
    { "PL", "*", "12", 12 },          { "PL", "*", "16", 16 },
    { "BR", "*", "L", 0 },            { "BR", "*", "10", 10 },         { "BR", "*", "12", 12 },
    { "BR", "*", "14", 14 },          { "BR", "*", "16", 16 },
    { "RU", "*", "0+", 0 },           { "RU", "*", "6+", 6 },          { "RU", "*", "12+", 12 },
    { "RU", "*", "16+", 16 },
    { "TR", "movie", "Genel \xC4\xB0zleyici Kitlesi", 0 }, { "TR", "series", "Genel \xC4\xB0zleyici", 0 },
    { "TR", "movie", "6A", 6 },       { "TR", "movie", "6+", 6 },      { "TR", "*", "7+", 7 },
    { "TR", "movie", "10A", 10 },     { "TR", "movie", "10+", 10 },    { "TR", "movie", "13A", 13 },
    { "TR", "*", "13+", 13 },         { "TR", "movie", "16+", 16 },
    { "AE", "movie", "G", 0 },        { "AE", "movie", "PG", 12 },     { "AE", "movie", "PG13", 13 },
    { "AE", "movie", "PG15", 15 },    { "AE", "movie", "15+", 15 },
    /* clang-format on */
  };
  for (size_t i = 0; i < sizeof C / sizeof *C; i++)
    if (!strcmp(C[i].cc, cc) && (!strcmp(C[i].kind, "*") || !strcmp(C[i].kind, kind)) && !strcasecmp(C[i].code, code))
      return C[i].age;
  return -1;
}
static void on_tv(int st, const unsigned char *body, size_t len, void *ud) {
  Ask *a = ud;
  if (st == -1) {
    free(a);
    return;
  }
  cJSON *j = st == 200 ? net_json(body) : NULL;
  a->answered = js_arr(j, "results") != NULL;
  const cJSON *c, *us, *x = NULL;
  pick(js_arr(j, "results"), a->cc, &c, &us);
  if (c && *js_str(c, "rating", ""))
    x = c;
  else if (us && *js_str(us, "rating", ""))
    x = us;
  Rating r;
  if (x) {
    fill(&r, js_str(x, "rating", ""), js_arr(x, "descriptors"));
    int age = x == c && !strcmp(a->type, "series") ? certificate_age(a->cc, "series", r.rating) : -1;
    r.certified = age >= 0;
    r.certifiedAge = age >= 0 ? age : 0;
  }
  net_json_free(j);
  if (!x && a->local && !a->answered) {
    wiki(a); /* (nobody answered: not kept) */
    return;
  }
  done(a, x ? &r : NULL);
}
static const cJSON *certified(const cJSON *x) {
  const cJSON *d;
  cJSON_ArrayForEach(d, js_arr(x, "release_dates"))
    if (*js_str(d, "certification", ""))
      return d;
  return NULL;
}
static void on_movie(int st, const unsigned char *body, size_t len, void *ud) {
  Ask *a = ud;
  if (st == -1) {
    free(a);
    return;
  }
  cJSON *j = st == 200 ? net_json(body) : NULL;
  a->answered = js_arr(j, "results") != NULL;
  const cJSON *c, *us, *d;
  pick(js_arr(j, "results"), a->cc, &c, &us);
  d = c ? certified(c) : NULL;
  if (!d && us)
    d = certified(us);
  Rating r;
  if (d) {
    fill(&r, js_str(d, "certification", ""), js_arr(d, "descriptors"));
    int age = c && certified(c) == d && !strcmp(a->type, "movie") ? certificate_age(a->cc, "movie", r.rating) : -1;
    /* Multiple cuts can share an IMDb ID. Do not admit an ambiguous rating. */
    const cJSON *release;
    cJSON_ArrayForEach(release, js_arr(c, "release_dates")) {
      const char *code = js_str(release, "certification", "");
      if (*code && strcmp(code, r.rating))
        age = -1;
    }
    r.certified = age >= 0;
    r.certifiedAge = age >= 0 ? age : 0;
  }
  net_json_free(j);
  if (d)
    done(a, &r);
  else
    wiki(a);
}
static void on_find(int st, const unsigned char *body, size_t len, void *ud) {
  Ask *a = ud;
  if (st == -1) {
    free(a);
    return;
  }
  cJSON *j = st == 200 ? net_json(body) : NULL;
  const cJSON *mv = cJSON_GetArrayItem(js_arr(j, "movie_results"), 0),
              *tv = cJSON_GetArrayItem(js_arr(j, "tv_results"), 0);
  char p[96];
  unsigned ok = 0;
  const cJSON *match = tv ? tv : mv;
  snprintf(a->title, sizeof a->title, "%s", js_str(match, tv ? "name" : "title", ""));
  snprintf(a->poster, sizeof a->poster, "%s", js_str(match, "poster_path", ""));
  snprintf(a->backdrop, sizeof a->backdrop, "%s", js_str(match, "backdrop_path", ""));
  snprintf(a->year, sizeof a->year, "%.4s", js_str(match, tv ? "first_air_date" : "release_date", ""));
  a->adult = js_bool(match, "adult", 0);
  a->answered = j && !match; /* (asked, and not there; else the certificate's own answer says) */
  if (tv) {
    snprintf(p, sizeof p, "/tv/%d/content_ratings", (int)js_num(tv, "id", 0));
    ok = tmdb_request(p, on_tv, a);
  } else if (mv) {
    snprintf(p, sizeof p, "/movie/%d/release_dates", (int)js_num(mv, "id", 0));
    ok = tmdb_request(p, on_movie, a);
  }
  net_json_free(j);
  if (!ok)
    wiki(a);
}
static void ask(const char *type, const char *id, RatingCb cb, void *ud, int local) {
  Rating z;
  memset(&z, 0, sizeof z);
  if (!id || strncmp(id, "tt", 2) || !id[2] || strspn(id + 2, "0123456789") != strlen(id + 2)) {
    cb(&z, ud);
    return;
  }
  if (strlen(id) >= sizeof ((Ask *)0)->id) {
    cb(&z, ud);
    return;
  }
  Ask *a = calloc(1, sizeof *a);
  if (!a) {
    cb(&z, ud);
    return;
  }
  a->cb = cb;
  a->ud = ud;
  a->local = local;
  snprintf(a->type, sizeof a->type, "%s", type && !strcmp(type, "series") ? "series" : "movie");
  snprintf(a->id, sizeof a->id, "%s", id);
  snprintf(a->lang, sizeof a->lang, "%.2s", i18n_lang());
  snprintf(a->k, sizeof a->k, "r%s%s%s", a->type, a->id, a->lang);
  snprintf(a->cc, sizeof a->cc, "US");
  for (size_t i = 0; i < sizeof RATE_CC / sizeof RATE_CC[0]; i++)
    if (!strcmp(RATE_CC[i][0], a->lang))
      snprintf(a->cc, sizeof a->cc, "%s", RATE_CC[i][1]);
  for (int i = 0; i < keptN; i++)
    if (!strcmp(kept[i].k, a->k)) {
      Rating r = kept[i].r;
      free(a);
      cb(&r, ud);
      return;
    }
  char p[64];
  snprintf(p, sizeof p, "/find/%s?external_source=imdb_id", a->id);
  if (!tmdb_request(p, on_find, a))
    wiki(a);
}
void rating_get(const char *type, const char *id, RatingCb cb, void *ud) {
  ask(type, id, cb, ud, 0);
}
void rating_get_local(const char *type, const char *id, RatingCb cb, void *ud) {
  ask(type, id, cb, ud, 1);
}
/* a certification as an age: digits as they are (12, 16), letters by what they mean in their country */
int rating_age(const Rating *r) {
  const char *s = r ? r->rating : "";
  if (!*s)
    return -1;
  if (strspn(s, "0123456789") == strlen(s))
    return atoi(s);
  if (!strcasecmp(s, "ALL"))
    return 0;
  static const struct {
    const char *c;
    int age;
  } M[] = { { "G", 0 },     { "TV-G", 0 },  { "TV-Y", 0 },     { "U", 0 },      { "L", 0 },
            { "AL", 0 },    { "TP", 0 },    { "A", 0 },        { "T", 0 },      { "PG", 7 },
            { "TV-PG", 7 }, { "TV-Y7", 7 }, { "TV-Y7-FV", 7 }, { "PG-13", 13 }, { "TV-14", 13 },
            { "12A", 12 },  { "R", 16 },    { "NC-17", 18 },   { "TV-MA", 18 }, { "X", 18 } };
  for (size_t i = 0; i < sizeof M / sizeof M[0]; i++)
    if (!strcasecmp(s, M[i].c))
      return M[i].age;
  int n = 0;
  for (const char *p = s; *p; p++)
    if (*p >= '0' && *p <= '9') {
      n = atoi(p);
      break;
    } /* "-12", "12+", "M/16": its number */
  return n > 0 && n <= 21 ? n : -1;
}

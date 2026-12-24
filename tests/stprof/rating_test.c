/* Exercise the real certificate lookup with offline TMDB fixtures. */
#include "core/kids.h"
#include "core/tmdb.h"
#include "core/i18n.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const char *response;
static int series;
static const char *lang = "es";
static int wikiCalls;

const char *i18n_lang(void) {
  return lang;
}
cJSON *net_json(const unsigned char *body) {
  return cJSON_Parse((const char *)body);
}
void net_json_free(cJSON *j) {
  cJSON_Delete(j);
}
unsigned net_get(const char *url, NetCb cb, void *ud) {
  wikiCalls++;
  (void)url;
  cb(404, (const unsigned char *)"{}", 2, ud);
  return 1;
}
unsigned tmdb_request(const char *path, NetCb cb, void *ud) {
  const char *body = response;
  if (!strncmp(path, "/find/", 6))
    body = series ? "{\"tv_results\":[{\"id\":2,\"name\":\"Show\"}]}"
                  : "{\"movie_results\":[{\"id\":1,\"title\":\"Film\"}]}";
  cb(200, (const unsigned char *)body, strlen(body), ud);
  return 1;
}
static void received(const Rating *rating, void *ud) {
  *(int *)ud = kids_allowed(rating, 7);
}
static char title[128];
static void received_title(const Rating *rating, void *ud) {
  (void)ud;
  snprintf(title, sizeof title, "%s", rating->title);
}
static const char *titled(const char *type, const char *id) {
  rating_get(type, id, received_title, NULL);
  return title;
}
static int allowed(const char *type, const char *id, const char *json) {
  response = json;
  int result = -1;
  rating_get(type, id, received, &result);
  assert(result >= 0);
  return result;
}
static Rating last;
static void remember(const Rating *rating, void *ud) {
  (void)ud;
  last = *rating;
}
static int serial;
/* the age Kids mode would give a certificate in a country: -1 when it is not admitted */
static int age_of(const char *language, const char *cc, const char *kind, const char *code) {
  char id[24], json[256];
  snprintf(id, sizeof id, "tt9%d", ++serial);
  series = !strcmp(kind, "series");
  lang = language;
  if (series)
    snprintf(json, sizeof json, "{\"results\":[{\"iso_3166_1\":\"%s\",\"rating\":\"%s\"}]}", cc, code);
  else
    snprintf(json, sizeof json,
             "{\"results\":[{\"iso_3166_1\":\"%s\",\"release_dates\":[{\"certification\":\"%s\"}]}]}", cc,
             code);
  response = json;
  last.certified = -1;
  rating_get(kind, id, remember, NULL);
  assert(last.certified >= 0);
  lang = "es";
  series = 0;
  return last.certified ? last.certifiedAge : -1;
}
/* Codes as TMDB's certification lists spell them (the movie and the TV list), per country: the age each one is read as */
static void certificate_table(void) {
  static const struct {
    const char *lang, *cc, *kind, *code;
    int age;
  } T[] = {
    { "en", "US", "movie", "G", 0 },          { "en", "US", "movie", "PG", 7 },
    { "en", "US", "movie", "PG-13", 13 },     { "en", "US", "movie", "R", -1 },
    { "en", "US", "movie", "NC-17", -1 },     { "en", "US", "movie", "NR", -1 },
    { "en", "US", "series", "TV-Y", 0 },      { "en", "US", "series", "TV-G", 0 },
    { "en", "US", "series", "TV-Y7", 7 },     { "en", "US", "series", "TV-PG", 7 },
    { "en", "US", "series", "TV-14", 14 },    { "en", "US", "series", "TV-MA", -1 },
    { "en", "US", "series", "G", -1 },        { "en", "US", "movie", "TV-G", -1 },
    { "de", "DE", "movie", "0", 0 },          { "de", "DE", "movie", "6", 6 },
    { "de", "DE", "series", "12", 12 },       { "de", "DE", "series", "16", 16 },
    { "de", "DE", "movie", "18", -1 },
    { "fr", "FR", "movie", "TP", 0 },         { "fr", "FR", "movie", "12", 12 },
    { "fr", "FR", "series", "10", 10 },       { "fr", "FR", "series", "16", 16 },
    { "fr", "FR", "series", "NR", -1 },       { "fr", "FR", "movie", "18", -1 },
    { "es", "ES", "movie", "A", 0 },          { "es", "ES", "movie", "Ai", 0 },
    { "es", "ES", "movie", "7", 7 },          { "es", "ES", "movie", "7i", 7 },
    { "es", "ES", "movie", "12", 12 },        { "es", "ES", "movie", "16", 16 },
    { "es", "ES", "movie", "18", -1 },        { "es", "ES", "movie", "X", -1 },
    { "es", "ES", "series", "ERI", 0 },       { "es", "ES", "series", "TP", 0 },
    { "es", "ES", "series", "10", 10 },       { "es", "ES", "series", "13", 13 },
    { "es", "ES", "series", "NR", -1 },       { "es", "ES", "movie", "10", -1 },
    { "it", "IT", "movie", "T", 0 },          { "it", "IT", "movie", "6+", 6 },
    { "it", "IT", "movie", "14+", 14 },       { "it", "IT", "movie", "18+", -1 },
    { "it", "IT", "movie", "12+", -1 },       { "it", "IT", "series", "T", 0 },
    { "it", "IT", "series", "VM12", 12 },     { "it", "IT", "series", "VM14", 14 },
    { "it", "IT", "series", "VM18", -1 },     { "it", "IT", "series", "BA", -1 },
    { "nl", "NL", "movie", "AL", 0 },         { "nl", "NL", "movie", "9", 9 },
    { "nl", "NL", "series", "14", 14 },       { "nl", "NL", "series", "16", 16 },
    { "nl", "NL", "series", "18", -1 },       { "nl", "NL", "series", "NR", -1 },
    { "pl", "PL", "series", "0", 0 },         { "pl", "PL", "series", "7", 7 },
    { "pl", "PL", "series", "16", 16 },       { "pl", "PL", "series", "18", -1 },
    { "pl", "PL", "movie", "b.o.", 0 },       { "pl", "PL", "movie", "12", 12 },
    { "pt", "BR", "movie", "L", 0 },          { "pt", "BR", "movie", "10", 10 },
    { "pt", "BR", "series", "14", 14 },       { "pt", "BR", "series", "16", 16 },
    { "pt", "BR", "series", "18", -1 },
    { "ru", "RU", "movie", "0+", 0 },         { "ru", "RU", "movie", "6+", 6 },
    { "ru", "RU", "series", "12+", 12 },      { "ru", "RU", "series", "16+", 16 },
    { "ru", "RU", "series", "18+", -1 },      { "ru", "RU", "movie", "NR", -1 },
    { "tr", "TR", "movie", "Genel \xC4\xB0zleyici Kitlesi", 0 },
    { "tr", "TR", "series", "Genel \xC4\xB0zleyici", 0 },
    { "tr", "TR", "movie", "6A", 6 },         { "tr", "TR", "movie", "10+", 10 },
    { "tr", "TR", "movie", "13A", 13 },       { "tr", "TR", "movie", "16+", 16 },
    { "tr", "TR", "series", "7+", 7 },        { "tr", "TR", "series", "13+", 13 },
    { "tr", "TR", "series", "18+", -1 },      { "tr", "TR", "movie", "15+", -1 },
    { "tr", "TR", "series", "6A", -1 },
    { "ar", "AE", "movie", "G", 0 },          { "ar", "AE", "movie", "PG", 12 },
    { "ar", "AE", "movie", "PG13", 13 },      { "ar", "AE", "movie", "PG15", 15 },
    { "ar", "AE", "movie", "18+", -1 },       { "ar", "AE", "series", "G", -1 },
    /* a code of another country's is nothing here */
    { "de", "DE", "movie", "TV-Y7", -1 },     { "fr", "FR", "movie", "PG", -1 },
  };
  for (size_t i = 0; i < sizeof T / sizeof *T; i++) {
    int age = age_of(T[i].lang, T[i].cc, T[i].kind, T[i].code);
    if (age != T[i].age)
      fprintf(stderr, "%s %s \"%s\": age %d, expected %d\n", T[i].cc, T[i].kind, T[i].code, age, T[i].age);
    assert(age == T[i].age);
  }
}
int main(void) {
  const char *local = "{\"results\":[{\"iso_3166_1\":\"ES\",\"release_dates\":[{\"certification\":\"7\"}]}]}";
  assert(allowed("movie", "tt1", local));
  assert(!strcmp(titled("movie", "tt1"), "Film")); /* the title of the match that was rated */
  assert(!allowed("series", "tt1", local)); /* wrong kind must not reuse the film's cached rating */
  assert(!allowed("movie", "tt2", "{\"results\":[]}"));
  assert(!allowed("movie", "tt3", "{\"results\":[{\"iso_3166_1\":\"US\",\"release_dates\":[{\"certification\":\"G\"}]}]}"));
  assert(!allowed("movie", "tt4", "{\"results\":[{\"iso_3166_1\":\"ES\",\"release_dates\":["
                                  "{\"certification\":\"7\"},{\"certification\":\"16\"}]}]}"));
  /* a code that is not one of the country's for that kind is no certificate: "1+" is not an ES film's */
  assert(!allowed("movie", "tt7",
                  "{\"results\":[{\"iso_3166_1\":\"ES\",\"release_dates\":[{\"certification\":\"1+\"}]}]}"));
  assert(!allowed("movie", "tt8",
                  "{\"results\":[{\"iso_3166_1\":\"ES\",\"release_dates\":[{\"certification\":\"TV-Y7\"}]}]}"));
  assert(!allowed("movie", "tt9",
                  "{\"results\":[{\"iso_3166_1\":\"ES\",\"release_dates\":[{\"certification\":\"16\"}]}]}"));
  series = 1;
  assert(allowed("series", "tt5", "{\"results\":[{\"iso_3166_1\":\"ES\",\"rating\":\"TP\"}]}"));
  assert(!allowed("series", "tt10",
                  "{\"results\":[{\"iso_3166_1\":\"ES\",\"rating\":\"G\"}]}")); /* a film's code on a series */
  assert(!allowed("series", "tt6", "{\"results\":[{\"iso_3166_1\":\"US\",\"rating\":\"TV-G\"}]}"));
  series = 0;
  /* Kids mode's lookup stays with TMDB: a title it cannot rate is none, with no Wikidata request and nothing kept, so
     the player's notice for the same title still gets its Wikidata try */
  response = "{\"results\":[]}";
  wikiCalls = 0;
  last.rating[0] = 'x';
  rating_get_local("movie", "tt30", remember, NULL);
  assert(wikiCalls == 0 && !last.rating[0] && !last.certified);
  rating_get("movie", "tt30", remember, NULL);
  assert(wikiCalls == 1 && !last.rating[0]);
  rating_get_local("movie", "tt30", remember, NULL); /* the answer kept by rating_get serves it now */
  assert(wikiCalls == 1);
  /* a title TMDB does rate is the same answer, kept for either */
  response = "{\"results\":[{\"iso_3166_1\":\"ES\",\"release_dates\":[{\"certification\":\"7\"}]}]}";
  rating_get_local("movie", "tt31", remember, NULL);
  assert(last.certified && last.certifiedAge == 7 && wikiCalls == 1);
  response = "{}";
  rating_get("movie", "tt31", remember, NULL);
  assert(last.certified && last.certifiedAge == 7 && wikiCalls == 1);
  /* a malformed ID never reaches Wikidata either */
  rating_get_local("movie", "x", remember, NULL);
  assert(wikiCalls == 1);
  certificate_table();
  puts("Kids regional certificates passed");
  return 0;
}

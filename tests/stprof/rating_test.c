/* Exercise the real certificate lookup with offline TMDB fixtures. */
#include "core/kids.h"
#include "core/tmdb.h"
#include "core/i18n.h"
#include <assert.h>
#include <stdio.h>

static const char *response;
static int series;

const char *i18n_lang(void) {
  return "es";
}
cJSON *net_json(const unsigned char *body) {
  return cJSON_Parse((const char *)body);
}
void net_json_free(cJSON *j) {
  cJSON_Delete(j);
}
unsigned net_get(const char *url, NetCb cb, void *ud) {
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
  puts("Kids regional certificates passed");
  return 0;
}

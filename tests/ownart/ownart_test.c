/* The pictures chosen for a title (core/ownart.c) with the store stood in for: what is taken out of TMDB's /images
   answer and in which order, and what is kept, given back and dropped. */
#include "core/ownart.h"
#include "core/store.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(c)                                           \
  do {                                                     \
    if (!(c)) {                                            \
      fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); \
      fails++;                                             \
    }                                                      \
  } while (0)
static int same(const char *a, const char *b) {
  return a && b && !strcmp(a, b);
}

/* ---- the stand-in: one branch ---- */
static cJSON *branch;
static unsigned serial = 1;
cJSON *store_node(const char *key) {
  return !strcmp(key, OWNART_KEY) ? branch : NULL;
}
int store_set_node(const char *key, cJSON *n) {
  if (n != branch)
    cJSON_Delete(branch);
  branch = n;
  serial++;
  return 1;
}
cJSON *store_branch(const char *key, int array) {
  if (!cJSON_IsObject(branch))
    store_set_node(key, cJSON_CreateObject());
  return branch;
}
unsigned store_serial(void) {
  return serial;
}
static void put(const char *json) {
  store_set_node(OWNART_KEY, json ? cJSON_Parse(json) : NULL);
}

static void test_parse(void) {
  static const char *const ANSWER = "{\"posters\":["
                                    "{\"file_path\":\"/none.jpg\",\"iso_639_1\":null},"
                                    "{\"file_path\":\"/en1.jpg\",\"iso_639_1\":\"en\"},"
                                    "{\"file_path\":\"/fr.jpg\",\"iso_639_1\":\"fr\"},"
                                    "{\"file_path\":\"/de.jpg\",\"iso_639_1\":\"de\"},"
                                    "{\"file_path\":\"/en1.jpg\",\"iso_639_1\":\"en\"},"
                                    "{\"file_path\":\"/en2.png\",\"iso_639_1\":\"en\"},"
                                    "{\"file_path\":\"/xx.jpg\",\"iso_639_1\":\"xx\"},"
                                    "{\"file_path\":\"/../etc.jpg\",\"iso_639_1\":\"de\"},"
                                    "{\"file_path\":\"https://example.com/a.jpg\",\"iso_639_1\":\"de\"},"
                                    "{\"file_path\":7},{},5,null],"
                                    "\"backdrops\":["
                                    "{\"file_path\":\"/words.jpg\",\"iso_639_1\":\"de\"},"
                                    "{\"file_path\":\"/plain.jpg\",\"iso_639_1\":null}],"
                                    "\"logos\":["
                                    "{\"file_path\":\"/a.svg\",\"iso_639_1\":\"de\"},"
                                    "{\"file_path\":\"/b.png\",\"iso_639_1\":\"ja\"}]}";
  static const char *const ORDER[] = { "/de.jpg", "/en1.jpg", "/en2.png", "/none.jpg", "/xx.jpg", "/fr.jpg" };
  OwnPic p[8];
  cJSON *j = cJSON_Parse(ANSWER);
  int n = ownart_parse(j, ART_POSTER, "de", p, 8);
  CHECK(n == 6);
  for (int i = 0; i < n && i < 6; i++)
    CHECK(same(p[i].path, ORDER[i]));
  CHECK(same(p[0].lang, "de") && same(p[3].lang, "") && same(p[4].lang, ""));
  CHECK(ownart_parse(j, ART_POSTER, "pt-BR", p, 8) == 6 && same(p[0].path, "/en1.jpg"));
  CHECK(ownart_parse(j, ART_POSTER, "de", p, 2) == 2 && same(p[1].path, "/en1.jpg"));
  CHECK(ownart_parse(j, ART_BG, "de", p, 8) == 2 && same(p[0].path, "/plain.jpg"));
  CHECK(ownart_parse(j, ART_LOGO, "de", p, 8) == 1 && same(p[0].path, "/b.png"));
  cJSON_Delete(j);
  j = cJSON_Parse("{\"posters\":{},\"status_code\":34}");
  CHECK(ownart_parse(j, ART_POSTER, "en", p, 8) == 0 && ownart_parse(NULL, ART_LOGO, "en", p, 8) == 0);
  cJSON_Delete(j);
}

static void test_names(void) {
  char u[128];
  CHECK(ownart_address("/aB-c_9.jpg", "w342", u, sizeof u) && same(u, "https://image.tmdb.org/t/p/w342/aB-c_9.jpg"));
  static const char *const BAD[] = { "",         "/",        "/.jpg",     "a.jpg",         "/a.svg",
                                     "/a.jpg?x", "/a/b.jpg", "/../a.jpg", "//e.com/a.jpg", "https://e.com/a.jpg",
                                     "/a.jpg.x", "/a b.jpg" };
  for (size_t i = 0; i < sizeof BAD / sizeof *BAD; i++) {
    CHECK(!ownart_address(BAD[i], "w342", u, sizeof u) && !u[0]);
    CHECK(!ownart_set("tt1", ART_POSTER, BAD[i]));
  }
  CHECK(!ownart_address(NULL, "w342", u, sizeof u));
  char small[20];
  CHECK(!ownart_address("/a.jpg", "w342", small, sizeof small) && !small[0]);
  CHECK(ownart_can("movie", "tt0137523") && ownart_can("series", "tmdb:1396"));
  CHECK(!ownart_can("channel", "tt0137523") && !ownart_can("movie", "kitsu:1") && !ownart_can("movie", "tt") &&
        !ownart_can("series", "tt0903747:1:2") && !ownart_can("movie", NULL) && !ownart_can(NULL, "tt1") &&
        !ownart_can("movie", "tt1234567890123456789012345"));
  CHECK(!ownart_set("kitsu:1", ART_POSTER, "/a.jpg") && !branch);
}

static void test_choice(void) {
  unsigned v = ownart_version();
  CHECK(!ownart_path("tt1", ART_POSTER) && !ownart_url(NULL, ART_POSTER));
  CHECK(ownart_set("tt1", ART_BG, NULL) && !branch); /* nothing to take back: nothing is written */
  CHECK(ownart_set("tt1", ART_POSTER, "/p.jpg") && ownart_version() != v);
  CHECK(ownart_set("tt1", ART_LOGO, "/l.png"));
  CHECK(same(ownart_path("tt1", ART_POSTER), "/p.jpg") && !ownart_path("tt1", ART_BG));
  CHECK(same(ownart_url("tt1", ART_LOGO), "https://image.tmdb.org/t/p/w500/l.png"));
  CHECK(!ownart_path("tt11", ART_POSTER) && !ownart_path("tt", ART_POSTER));
  v = ownart_version();
  serial++; /* something else in the store changed */
  CHECK(ownart_version() == v);
  ownart_hold(1);
  CHECK(!ownart_path("tt1", ART_POSTER) && !ownart_url("tt1", ART_LOGO) && ownart_version() == v);
  ownart_hold(0);
  CHECK(ownart_set("tt1", ART_POSTER, NULL) && !ownart_path("tt1", ART_POSTER) && ownart_path("tt1", ART_LOGO));
  CHECK(ownart_set("tt1", ART_LOGO, NULL) && !cJSON_GetArraySize(branch)); /* with none left the title goes too */
}

static void test_bounds(void) {
  char id[16];
  put(NULL);
  for (int i = 0; i < OWNART_MAX; i++) {
    snprintf(id, sizeof id, "tt%d", i);
    CHECK(ownart_set(id, ART_POSTER, "/p.jpg"));
  }
  CHECK(ownart_set("tt0", ART_BG, "/b.jpg")); /* chosen for again: now the latest */
  CHECK(ownart_set("tmdb:5", ART_POSTER, "/n.jpg"));
  CHECK(cJSON_GetArraySize(branch) == OWNART_MAX);
  CHECK(!ownart_path("tt1", ART_POSTER) && ownart_path("tt2", ART_POSTER) && ownart_path("tmdb:5", ART_POSTER));
  CHECK(ownart_path("tt0", ART_POSTER) && ownart_path("tt0", ART_BG));
}

static void test_foreign(void) { /* a store from elsewhere: only what could have been chosen here counts */
  unsigned v = ownart_version();
  put("{\"tt1\":{\"p\":\"https://e.com/x.jpg\",\"b\":\"/ok.jpg\",\"l\":3},\"x\":{\"p\":\"/a.jpg\"},\"tt2\":\"no\"}");
  CHECK(ownart_version() != v); /* (another profile's) */
  CHECK(!ownart_path("tt1", ART_POSTER) && ownart_path("tt1", ART_BG) && !ownart_path("tt1", ART_LOGO));
  CHECK(!ownart_path("x", ART_POSTER) && !ownart_path("tt2", ART_POSTER));
  put("[1,2]");
  CHECK(!ownart_path("tt1", ART_BG));
  CHECK(ownart_set("tt1", ART_BG, "/ok.jpg") && ownart_path("tt1", ART_BG));
  put(NULL);
  CHECK(!ownart_path("tt1", ART_BG));
}

int main(void) {
  test_names();
  test_parse();
  test_choice();
  test_bounds();
  test_foreign();
  cJSON_Delete(branch);
  if (fails)
    return fprintf(stderr, "ownart: %d failed\n", fails), 1;
  puts("ownart: ok");
  return 0;
}

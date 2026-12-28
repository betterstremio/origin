/* addon addresses: the transport URL's base, and the request URLs built on it (issue #5: Meteor carries its whole
   setup in the address, often past 512 characters; addons with a ?query keep it on every request, as the official core)
 */
#include "core/addons.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* addons.c asks the store for the addon list only in code this test does not reach */
cJSON *sb_addons(void) {
  return NULL;
}
int sb_addon_on(const cJSON *a) {
  (void)a;
  return 1;
}

static int fails;
static void eq(const char *what, const char *got, const char *want) {
  if (strcmp(got, want)) {
    fails++;
    printf("FAIL %s\n  got  %s\n  want %s\n", what, got, want);
  } else
    printf("ok   %s\n", what);
}
static void base_of(const char *transport, char *out, size_t cap) {
  cJSON *ad = cJSON_CreateObject();
  cJSON_AddStringToObject(ad, "transportUrl", transport);
  addon_base(ad, out, cap);
  cJSON_Delete(ad);
}
int main(void) {
  char b[ADDON_URL_MAX], u[ADDON_URL_MAX + 512];
  base_of("https://v3-cinemeta.strem.io/manifest.json", b, sizeof b);
  eq("plain base", b, "https://v3-cinemeta.strem.io");
  addon_url(u, sizeof u, b, "meta", "movie", "tt0816692", NULL);
  eq("plain meta", u, "https://v3-cinemeta.strem.io/meta/movie/tt0816692.json");
  base_of("https://x.example/abc/", b, sizeof b);
  eq("no manifest.json, trailing slash", b, "https://x.example/abc");

  /* a ?query stays on every request, after the path */
  base_of("https://q.example/cfg/manifest.json?token=a1&lang=hu", b, sizeof b);
  eq("query base", b, "https://q.example/cfg?token=a1&lang=hu");
  addon_url(u, sizeof u, b, "stream", "series", "tt1:1:2", NULL);
  eq("query stream", u, "https://q.example/cfg/stream/series/tt1%3A1%3A2.json?token=a1&lang=hu");
  addon_url(u, sizeof u, b, "subtitles", "movie", "tt1", "videoSize=5");
  eq("query subtitles", u, "https://q.example/cfg/subtitles/movie/tt1/videoSize=5.json?token=a1&lang=hu");
  addon_join(u, sizeof u, b, "/catalog/movie/top");
  eq("query catalog path", u, "https://q.example/cfg/catalog/movie/top?token=a1&lang=hu");
  {
    char p[ADDON_URL_MAX + 512];
    snprintf(p, sizeof p, "%s", u);
    addon_join(u, sizeof u, p, "/skip=20.json");
    eq("query catalog page", u, "https://q.example/cfg/catalog/movie/top/skip=20.json?token=a1&lang=hu");
  }

  /* a Meteor-sized address (1500 characters of setup) comes through whole */
  char tok[1501];
  for (int i = 0; i < 1500; i++)
    tok[i] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_"[(i * 7) % 64];
  tok[1500] = 0;
  char t[1700], want[2000];
  snprintf(t, sizeof t, "https://meteor.example/%s/manifest.json", tok);
  base_of(t, b, sizeof b);
  snprintf(want, sizeof want, "https://meteor.example/%s", tok);
  eq("long base kept whole", b, want);
  addon_url(u, sizeof u, b, "stream", "movie", "tt0816692", NULL);
  snprintf(want, sizeof want, "https://meteor.example/%s/stream/movie/tt0816692.json", tok);
  eq("long stream URL kept whole", u, want);
  /* a whole sign-in in the address (8000 characters): short and legible in the lists, whole on the way out */
  {
    static char big[8001], url[9000], full[9000];
    for (int i = 0; i < 8000; i++)
      big[i] = "0123456789abcdef"[(i * 7 + i / 16) % 16];
    snprintf(url, sizeof url, "https://videos.example/%s/manifest.json", big);
    base_of(url, b, sizeof b);
    addon_url(u, sizeof u, b, "meta", "YouTube", "yt_id:abc", NULL);
    eq("long: on its own host", strncmp(b, "https://videos.example/", 23) ? "no" : "yes", "yes");
    eq("long: short in the lists", strlen(b) < 80 && !strstr(b, "0123456789abcdef0123") ? "yes" : "no", "yes");
    char *f = addon_full(u);
    snprintf(full, sizeof full, "https://videos.example/%s/meta/YouTube/yt_id%%3Aabc.json", big);
    eq("long: whole on the way out", f ? f : "(none)", full);
    free(f);
    snprintf(url, sizeof url, "https://videos.example/manifest.json?setup=%s", big);
    char b2[ADDON_URL_MAX];
    base_of(url, b2, sizeof b2);
    eq("long: another address, another stand-in", strcmp(b, b2) ? "yes" : "no", "yes");
    addon_join(u, sizeof u, b2, "/catalog/YouTube/a.json");
    f = addon_full(u);
    snprintf(full, sizeof full, "https://videos.example/catalog/YouTube/a.json?setup=%s", big);
    eq("long: its query last", f ? f : "(none)", full);
    free(f);
    eq("long: an ordinary address is left alone", addon_full("https://videos.example/x/meta/a/b.json") ? "no" : "yes",
       "yes");
    eq("long: an unknown stand-in", addon_full("https://videos.example/.long/0123456789abcdef/a.json") ? "no" : "yes",
       "yes");
  }
  /* a catalog asked with a genre picked from its options: that one, whether or not it is required, and the other
     required properties as the default row has them */
  {
    char x[200];
    cJSON *req =
              cJSON_Parse("{\"extra\":[{\"name\":\"genre\",\"isRequired\":true,\"options\":[\"Sports\",\"News\"]}]}"),
          *opt = cJSON_Parse("{\"extra\":[{\"name\":\"genre\",\"options\":[\"Docs\"]},{\"name\":\"search\"}]}"),
          *two = cJSON_Parse("{\"extra\":[{\"name\":\"year\",\"isRequired\":true,\"options\":[\"2025\",\"2024\"]},"
                             "{\"name\":\"genre\",\"isRequired\":true,\"options\":[\"A\"]}]}"),
          *bad = cJSON_Parse("{\"extra\":[{\"name\":\"search\",\"isRequired\":true},{\"name\":\"genre\"}]}"),
          *old = cJSON_Parse("{\"extraSupported\":[\"genre\"]}");
    eq("genre picked, required", addon_cat_extra_with(req, "genre", "News", x, sizeof x) ? "-1" : x, "genre=News");
    eq("genre picked, optional", addon_cat_extra_with(opt, "genre", "Docs", x, sizeof x) ? "-1" : x, "genre=Docs");
    eq("genre with spaces encoded", addon_cat_extra_with(req, "genre", "Movies and series", x, sizeof x) ? "-1" : x,
       "genre=Movies%20and%20series");
    eq("other required kept", addon_cat_extra_with(two, "genre", "B", x, sizeof x) ? "-1" : x, "year=2025&genre=B");
    eq("other required without options", addon_cat_extra_with(bad, "genre", "Docs", x, sizeof x) ? "-1" : x, "-1");
    eq("old short form", addon_cat_extra_with(old, "genre", "News", x, sizeof x) ? "-1" : x, "genre=News");
    const char *nm = "";
    int rq = -1;
    cJSON *ch = cJSON_Parse(
              "{\"extra\":[{\"name\":\"search\",\"options\":[\"a\",\"b\"]},{\"name\":\"year\",\"isRequired\":true,"
              "\"options\":[\"2026\",\"2025\"]},{\"name\":\"genre\",\"options\":[\"X\",\"Y\"]}]}"),
          *yr = cJSON_Parse(
              "{\"extra\":[{\"name\":\"year\",\"isRequired\":true,\"options\":[\"2026\",\"2025\"]},{\"name\":"
              "\"skip\"}]}"),
          *one = cJSON_Parse("{\"extra\":[{\"name\":\"genre\",\"options\":[\"X\"]},{\"name\":\"skip\"}]}");
    eq("to choose from: the genre first", addon_cat_choices(ch, &nm, &rq) && !rq ? nm : "-", "genre");
    eq("to choose from: a year it needs", addon_cat_choices(yr, &nm, &rq) && rq ? nm : "-", "year");
    eq("nothing to choose", addon_cat_choices(one, &nm, &rq) || addon_cat_choices(old, &nm, &rq) ? "some" : "none",
       "none");
    cJSON_Delete(ch);
    cJSON_Delete(yr);
    cJSON_Delete(one);
    cJSON_Delete(req);
    cJSON_Delete(opt);
    cJSON_Delete(two);
    cJSON_Delete(bad);
    cJSON_Delete(old);
  }
  printf(fails ? "%d FAILED\n" : "all passed\n", fails);
  return fails != 0;
}

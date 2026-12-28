/* the lists of subtitles for a video: an answer with many languages keeps every one of them */
#include "core/stremio.h"
#include "core/subs.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

void stub_body(const unsigned char *b, size_t n);
extern cJSON *stub_addons;

static SubEntry *got;
static int gotN, done;
static void on_list(SubEntry *l, int n, int ok, void *ud) {
  (void)ud;
  assert(ok);
  got = l, gotN = n, done = 1;
}
static void on_find(SubEntry *l, int n, int final, int ok, int preferredPending, const SubFindSource *sources, int nsrc,
                    void *ud) {
  (void)ok, (void)preferredPending, (void)sources, (void)nsrc, (void)ud;
  free(got);
  got = l, gotN = n, done = final;
}
/* an answer with `each` files for each of the first `langs` languages, one language after the other */
static void answer(int langs, int each) {
  size_t cap = (size_t)langs * (size_t)each * 80 + 64, at = 0;
  char *b = malloc(cap);
  const char *name;
  at += (size_t)snprintf(b, cap, "{\"subtitles\":[");
  for (int l = 0; l < langs; l++)
    for (int k = 0; k < each; k++)
      at += (size_t)snprintf(b + at, cap - at, "%s{\"lang\":\"%s\",\"url\":\"http://test.invalid/%d/%d.srt\"}",
                             l || k ? "," : "", subs_lang_option(l, &name), l, k);
  at += (size_t)snprintf(b + at, cap - at, "]}");
  stub_body((const unsigned char *)b, at);
  free(b);
}
static void wait_done(void) {
  for (int i = 0; i < 5000 && !done; i++) {
    subs_pump();
    usleep(1000);
  }
  assert(done);
}
/* how many of the first `langs` languages have at least `least` files, each file listed once, numbered 1, 2, 3... */
static int have(int langs, int least) {
  int ok = 0;
  for (int l = 0; l < langs; l++) {
    const char *name, *code = subs_lang_option(l, &name);
    int n = 0, sum = 0;
    for (int i = 0; i < gotN; i++)
      if (!strcmp(got[i].lang, code))
        n++, sum += got[i].n;
    assert(n <= 12 && sum == n * (n + 1) / 2);
    ok += n >= least;
  }
  return ok;
}
static void check(const char *what, int langs, int least, int total) {
  int ok = have(langs, least);
  if (ok != langs || gotN != total) {
    printf("FAILED: %s: %d of %d languages with %d files, %d files\n", what, ok, langs, least, gotN);
    exit(1);
  }
  free(got);
  got = NULL, gotN = done = 0;
}
int main(void) {
  /* the built-in list */
  answer(46, 10);
  subs_list("series", "tt1:1:1", "", on_list, NULL);
  wait_done();
  check("built-in, 46 languages", 46, 10, 460);
  answer(3, 20);
  subs_list("movie", "tt1", "", on_list, NULL);
  wait_done();
  check("built-in, 12 for each language", 3, 12, 36);

  /* the provider's own codes: both Spanish ones are Spanish, by their own names */
  static const char es[] = "{\"subtitles\":[{\"lang\":\"spn\",\"url\":\"http://test.invalid/1\"},"
                           "{\"lang\":\"spl\",\"url\":\"http://test.invalid/2\"}]}";
  stub_body((const unsigned char *)es, sizeof es - 1);
  subs_list("movie", "tt1", "", on_list, NULL);
  wait_done();
  assert(gotN == 2 && !strcmp(got[0].lang, "spa") && !strcmp(got[1].lang, "spa"));
  assert(!strcmp(got[0].name, "Spanish (EU)") && !strcmp(got[1].name, "Spanish (LA)"));
  free(got);
  got = NULL, gotN = done = 0;

  /* the files made for the release that plays come first, its number 1 the one turned on by itself */
  static const char rel[] =
      "{\"subtitles\":["
      "{\"lang\":\"eng\",\"url\":\"http://test.invalid/cam\",\"subtitleFileName\":\"Some Film 2019 NEW 720p HDCAM x264-iMaX.srt\"},"
      "{\"lang\":\"eng\",\"url\":\"http://test.invalid/plain\",\"subtitleFileName\":\"some film.srt\"},"
      "{\"lang\":\"eng\",\"url\":\"http://test.invalid/cd1\",\"subtitleFileName\":\"Some.Film.2019.BluRay.CD1.srt\"},"
      "{\"lang\":\"eng\",\"url\":\"http://test.invalid/web\",\"subtitleFileName\":\"Some.Film.2019.1080p.WEB-DL.x264-NTG.srt\"},"
      "{\"lang\":\"eng\",\"url\":\"http://test.invalid/blu\",\"subtitleFileName\":\"x.srt\",\"releaseFormat\":\"BluRay\"},"
      "{\"lang\":\"eng\",\"url\":\"http://test.invalid/same\",\"subtitleFileName\":\"Some.Film.2019.1080p.BluRay.x264-SPARKS.srt\"}]}";
  static const char *const order[][6] = {
    { "same", "blu", "plain", "web", "cam", "cd1" }, /* a Blu-ray plays */
    { "web", "plain", "blu", "same", "cam", "cd1" }, /* a web release, by its kind */
    { "cam", "plain", "web", "blu", "same", "cd1" }, /* one made in the cinema */
    { "plain", "web", "blu", "same", "cam", "cd1" }, /* nothing is known of it */
    { "same", "blu", "plain", "web", "cam", "cd1" }
  }; /* a Blu-ray kept as .ts: that ending is no telesync */
  static const char *const plays[] = { "Some.Film.2019.1080p.BluRay.x264-SPARKS.mkv", "Torrentio 4k Some Film WEBRip",
                                       "Some.Film.HDTS.mkv", "", "Some.Film.2019.1080p.BluRay.x264-SPARKS.ts" };
  for (int k = 0; k < 5; k++) {
    stub_body((const unsigned char *)rel, sizeof rel - 1);
    subs_list("movie", "tt1", plays[k], on_list, NULL);
    wait_done();
    assert(gotN == 6);
    for (int i = 0; i < 6; i++)
      if (strcmp(strrchr(got[i].url, '/') + 1, order[k][i]) || got[i].n != i + 1) {
        printf("FAILED: %s: %d is %s\n", plays[k], i + 1, got[i].url);
        exit(1);
      }
    free(got);
    got = NULL, gotN = done = 0;
  }

  /* a word of the title is not the kind of release */
  assert(subs_rel_kind("Charlottes.Web.2006.1080p.BluRay.x264-AAA") == 1);
  assert(subs_rel_kind("Charlotte's Web (1973) DVDRip") == 3 && !subs_rel_kind("Charlottes.Web.2006.srt"));
  assert(subs_rel_kind("The.Cam.S01E02.720p.HDTV.x264") == 5 && subs_rel_kind("Some.Film.BluRay.720p") == 1);
  assert(subs_rel_kind("Some.Film.2019.TS.x264.mkv") == 4 && !subs_rel_kind("Some.Film.2019.ts"));
  assert(subs_rel_kind("2012.2009.WEB-DL") == 2);

  /* another episode is no match, however the two are written; a file of two episodes is of both */
  assert(subs_rel_score("Show.S02E05.720p.HDTV.x264", "Show.2x05.720p.HDTV.x264") > 0);
  assert(!subs_rel_score("Show.S02E05.720p.HDTV.x264", "Show.2x06.720p.HDTV.x264"));
  assert(!subs_rel_score("Show.2x05.720p.HDTV.x264", "Show.S02.E06.720p.HDTV.x264"));
  assert(!subs_rel_score("Show.S02E05.720p.HDTV.x264", "Show.S03E05.720p.HDTV.x264"));
  assert(subs_rel_score("Show.S02E05E06.720p.HDTV.x264", "Show.S02E06.720p.HDTV.x264") > 0);
  assert(subs_rel_score("Show.S02E06.720p.HDTV.x264", "Show.S02E05-E06.720p.HDTV.x264") > 0);
  assert(!subs_rel_score("Show.S02E05E06.720p.HDTV.x264", "Show.S02E07.720p.HDTV.x264"));
  assert(subs_rel_score("Film.1920x1080.x264", "Film.1280x720.x264") > 0);
  assert(subs_rel_kind("The.Cam.1x02.720p.HDTV") == 5);

  /* what a row says of its file; the makers' talk, the extras and the signs alone come last */
  static const char said[] =
      "{\"subtitles\":["
      "{\"lang\":\"eng\",\"url\":\"http://test.invalid/1\",\"subtitleFileName\":\"A.Film.2019.BluRay.x265-HiQVE.eng.forced.srt\"},"
      "{\"lang\":\"eng\",\"url\":\"http://test.invalid/2\",\"subtitleFileName\":\"A.Film.2019.1080p.WEBRip.x264-[YTS.LT]-HI.srt\",\"releaseGroup\":\"EVO\"},"
      "{\"lang\":\"eng\",\"url\":\"http://test.invalid/3\",\"subtitleFileName\":\"A-Film-BluRay-720p.srt\"},"
      "{\"lang\":\"eng\",\"url\":\"http://test.invalid/4\",\"subtitleFileName\":\"A.Film.2019.1080p.WEB-DL.srt\"}]}";
  static const char *const made[] = { "Blu-ray", "WEB YTS", "WEB", "Blu-ray HiQVE" };
  stub_body((const unsigned char *)said, sizeof said - 1);
  subs_list("movie", "tt1", "A.Film.2019.BluRay.mkv", on_list, NULL);
  wait_done();
  assert(gotN == 4);
  for (int i = 0; i < 4; i++)
    if (strcmp(got[i].made, made[i])) {
      printf("FAILED: row %d says \"%s\"\n", i + 1, got[i].made);
      exit(1);
    }
  free(got);
  got = NULL, gotN = done = 0;

  /* an add-on's */
  stub_addons = cJSON_CreateArray();
  cJSON_AddItemToArray(stub_addons, cJSON_CreateObject());
  const SubQuery q = { .type = "movie", .vid = "tt1" };
  answer(20, 14);
  subs_find(&q, NULL, 0, "", on_find, NULL);
  wait_done();
  check("add-on, 12 for each language", 20, 12, 240);
  answer(60, 12);
  subs_find(&q, NULL, 0, "", on_find, NULL);
  wait_done();
  check("add-on, 60 languages", 60, 6, 400);
  cJSON_Delete(stub_addons);
  puts("subtitle lists: ok");
  return 0;
}

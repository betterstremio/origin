/* tests/subs2: the second subtitle (src/core/subs2.c) with the network stubbed: a load waits until the test answers */
#include "core/subs2.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int bad, asked, lists;
#define OK(c) ((c) ? 0 : (bad++, printf("FAILED line %d: %s\n", __LINE__, #c)))
static char askedUrl[1024];
static void (*waitCb)(int, Cue *, int, void *);
static void *waitUd;
void subs_load(const char *url, void (*cb)(int status, Cue *cues, int n, void *ud), void *ud) {
  asked++;
  snprintf(askedUrl, sizeof askedUrl, "%s", url);
  waitCb = cb;
  waitUd = ud;
}
void subs_free(Cue *c, int n) {
  if (c)
    lists--;
  for (int i = 0; i < n; i++)
    free(c[i].t);
  free(c);
}
static Cue *cues(const double (*t)[2], int n) {
  Cue *c = calloc((size_t)n, sizeof *c);
  lists++;
  for (int i = 0; i < n; i++) {
    char b[8];
    snprintf(b, sizeof b, "%d", i);
    c[i] = (Cue){ t[i][0], t[i][1], strdup(b) };
  }
  return c;
}
static const double T3[][2] = { { 10, 20 }, { 1, 30 }, { 12, 13 }, { 40, 41 } };

static SubEntry E(const char *lang, const char *url, int from, int hm, int pref) {
  SubEntry e;
  memset(&e, 0, sizeof e);
  snprintf(e.lang, sizeof e.lang, "%s", lang);
  snprintf(e.url, sizeof e.url, "%s", url);
  e.from = from;
  e.hm = hm;
  e.preferred = pref;
  return e;
}
static Subs2In in;
static int tick(double dt) {
  in.now += dt;
  return subs2_tick(&in);
}
static void answer(int status, int n) {
  waitCb(status, n ? cues(T3, n) : NULL, n, waitUd);
}

int main(void) {
  SubEntry adx[] = { E("spa", "a1", SUB_ADDON, 0, 0), E("eng", "a2", SUB_ADDON, 0, 0), E("spa", "a3", SUB_ADDON, 0, 1),
                     E("por", "a4", SUB_ADDON, 0, 0) },
           ext[] = { E("eng", "o1", SUB_FALLBACK, 0, 0), E("spa", "o2", SUB_FALLBACK, 1, 0),
                     E("spa", "o3", SUB_FALLBACK, 0, 0) };
  in = (Subs2In){ "", { adx, ext }, { 4, 3 }, "a2", "eng", 1, 0, 100 };
  /* off: nothing is asked */
  OK(tick(1) == 0 && !asked && !*subs2_url());

  /* the best file: the video's hash, the stream's own, the preferred add-on, OpenSubtitles, the others */
  in.lang = "spa";
  OK(!strcmp(subs2_best(&in)->url, "o2"));
  ext[1].hm = 0;
  OK(!strcmp(subs2_best(&in)->url, "a3"));
  adx[0].from = SUB_STREAM;
  OK(!strcmp(subs2_best(&in)->url, "a1"));
  adx[0].from = SUB_ADDON;
  adx[2].preferred = 0;
  OK(!strcmp(subs2_best(&in)->url, "o2"));
  in.firstUrl = "o2"; /* (never the first one's file) */
  OK(!strcmp(subs2_best(&in)->url, "o3"));
  in.firstUrl = "a2";
  in.lang = "pob"; /* Portuguese for Brazilian, as the first one does */
  OK(!strcmp(subs2_best(&in)->url, "a4"));
  in.lang = "jpn";
  OK(!subs2_best(&in) && tick(1) == 0 && !asked);
  in.lang = "eng"; /* the first one's language: the same words twice */
  OK(tick(1) == 0 && !asked);

  /* it waits for the picture, then for what goes first, but not for ever */
  subs2_reset();
  in.lang = "spa";
  in.playing = 0;
  OK(tick(20) == 0 && !asked);
  in.playing = in.busy = 1;
  tick(1);
  tick(5);
  OK(!asked);
  tick(5);
  OK(asked == 1 && !strcmp(askedUrl, "o2") && subs2_loading());
  in.busy = 0;
  answer(200, 4);
  OK(tick(1) == SUBS2_CHANGED && !subs2_loading() && tick(1) == 0 && asked == 1);

  /* the lines at a time: the last two, in order, though the file's are not */
  const char *l[2];
  OK(subs2_at(0, l) == 0 && subs2_at(35, l) == 0 && subs2_at(50, l) == 0);
  OK(subs2_at(5, l) == 1 && !strcmp(l[0], "1"));
  OK(subs2_at(15, l) == 2 && !strcmp(l[0], "1") && !strcmp(l[1], "0"));
  OK(subs2_at(12.5, l) == 2 && !strcmp(l[0], "0") && !strcmp(l[1], "2"));
  OK(subs2_at(25, l) == 1 && !strcmp(l[0], "1")); /* (a long one behind two that ended) */
  OK(subs2_at(40, l) == 1 && !strcmp(l[0], "3"));

  /* the first one turns to its language: it goes, and comes back after; off lets the lines go */
  in.firstLang = "spa";
  OK(tick(1) == SUBS2_CHANGED && !*subs2_url() && subs2_at(15, l) == 0 && lists == 0);
  in.firstLang = "eng";
  tick(1);
  OK(asked == 2 && subs2_loading());
  in.lang = "";
  OK(tick(1) == SUBS2_CHANGED && !*subs2_url());
  answer(200, 4); /* an answer for what was let go */
  OK(lists == 0 && subs2_at(15, l) == 0 && tick(1) == 0);

  /* a file that fails: once more when the server was busy, then the next best; none left: silence */
  subs2_reset();
  asked = 0;
  in.lang = "spa";
  tick(1);
  answer(503, 0);
  tick(1);
  OK(asked == 1 && subs2_loading());
  tick(2);
  OK(asked == 2 && !strcmp(askedUrl, "o2"));
  answer(503, 0);
  OK(tick(1) == SUBS2_CHANGED && !strcmp(askedUrl, "o3"));
  answer(404, 0);
  tick(1);
  OK(!strcmp(askedUrl, "a1"));
  answer(404, 0);
  tick(1);
  answer(200, 0);
  OK(!strcmp(askedUrl, "a3") && asked == 5);
  tick(1);
  tick(9);
  OK(asked == 5 && !*subs2_url());

  /* a file picked by hand: at once, in the first one's language too; its failure is told */
  subs2_reset();
  in.playing = 1;
  in.lang = "eng";
  subs2_pick("o1", "eng");
  OK(!strcmp(askedUrl, "o1"));
  tick(1);
  answer(200, 1);
  OK(tick(1) == SUBS2_CHANGED && !strcmp(subs2_url(), "o1"));
  /* it is on, and picked again: asked for once more, and its lines stay until the new ones are in */
  int n0 = asked;
  subs2_pick("o1", "eng");
  subs2_pick("o1", "eng"); /* (once at a time) */
  OK(asked == n0 + 1 && subs2_loading() && lists == 1);
  answer(404, 0);
  OK(tick(1) == (SUBS2_CHANGED | SUBS2_FAILED) && !subs2_loading() && !strcmp(subs2_url(), "o1") && lists == 1);
  subs2_pick("o1", "eng");
  answer(200, 3);
  OK(tick(1) == SUBS2_CHANGED && !subs2_loading() && !strcmp(subs2_url(), "o1") && lists == 1);
  subs2_pick("a2x", "eng");
  answer(404, 0);
  OK(tick(1) == (SUBS2_CHANGED | SUBS2_FAILED) && !*subs2_url());

  /* another video: a late answer is dropped, nothing is left */
  in.lang = "spa";
  tick(1);
  OK(subs2_loading());
  subs2_reset();
  answer(200, 4);
  OK(lists == 0 && !*subs2_url() && subs2_at(15, l) == 0);

  /* its place: at the top, under what the first one has there, nowhere when there is no room */
  SubBox b[2] = { { 100, 60, 500, 120 }, { 100, 900, 500, 1000 } };
  OK(subs2_place(200, 400, 80, 86, 1000, b + 1, 1) == 86);
  OK(subs2_place(200, 400, 80, 86, 1000, b, 2) == 128);
  OK(subs2_place(600, 800, 80, 86, 1000, b, 2) == 86); /* (beside it) */
  OK(subs2_place(200, 400, 80, 86, 200, b, 2) == -1);
  OK(subs2_place(200, 400, 800, 86, 1000, b, 2) == -1);
  int n = subs2_box(b, 0, 2, (SubBox){ 0, 0, 10, 10 });
  n = subs2_box(b, n, 2, (SubBox){ 12, 2, 30, 12 });
  OK(n == 1 && b[0].x1 == 30 && b[0].y1 == 12);
  n = subs2_box(b, n, 2, (SubBox){ 0, 500, 10, 510 });
  n = subs2_box(b, n, 2, (SubBox){ 0, 900, 10, 910 });
  OK(n == 2 && b[1].y0 == 500 && b[1].y1 == 910);

  OK(subs2_rtl("لم أقل") && subs2_rtl("OK שלום") && subs2_rtl("\xef\xbb\xbc"));
  OK(!subs2_rtl("Señor «ты» 雨") && !subs2_rtl("\xd5\x80\xd6\x80 \xef\xbb\xbf") && !subs2_rtl(""));
  printf(bad ? "subs2: %d FAILED\n" : "subs2: ok\n", bad);
  return bad != 0;
}

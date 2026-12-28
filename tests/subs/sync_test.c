/* Auto-sync against other subtitles (core/subsync.c): what the check the app makes by itself may move, and what it
   leaves alone. The "network" serves subtitles made here: "a<n>" says the film's words n seconds late. */
#include "core/net.h"
#include "core/subsync.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define LINES 240
static int fails;
#define CHECK(c, ...)                     \
  do {                                    \
    int ok_ = (c);                        \
    printf("%s ", ok_ ? "ok  " : "FAIL"); \
    printf(__VA_ARGS__);                  \
    puts("");                             \
    fails += !ok_;                        \
  } while (0)

static double at(int i) { /* when line i is said: uneven, as talk is */
  static double t[LINES];
  if (!t[1]) {
    unsigned s = 7;
    double v = 30;
    for (int k = 0; k < LINES; k++) {
      s = s * 1103515245u + 12345u;
      v += 2.4 + (s >> 16 & 1023) / 128.0;
      t[k] = v;
    }
  }
  return t[i];
}
static void words(int i, char *o, size_t cap) {
  snprintf(o, cap, "word%d river%d stone%d", i * 7 % 211, i * 13 % 197, i * 29 % 223);
}
static void stamp(double v, char *o, size_t cap) {
  int ms = (int)lround(v * 1000);
  snprintf(o, cap, "%02d:%02d:%02d,%03d", ms / 3600000, ms / 60000 % 60, ms / 1000 % 60, ms % 1000);
}
int net_stream_sync(const char *url, int timeoutMs, int (*cb)(const unsigned char *, size_t, void *), void *ud) {
  (void)timeoutMs;
  const char *n = strrchr(url, '/');
  double late = n && n[1] == 'a' ? atof(n + 2) : 0;
  for (int i = 0; i < LINES; i++) {
    char a[32], b[32], w[80], l[200];
    stamp(at(i) + late, a, sizeof a);
    stamp(at(i) + late + 1.8, b, sizeof b);
    words(i, w, sizeof w);
    int k = snprintf(l, sizeof l, "%d\n%s --> %s\n%s\n\n", i + 1, a, b, w);
    if (!cb((const unsigned char *)l, (size_t)k, ud))
      return 0;
  }
  return 200;
}
static SyncRef ref(const char *url, const char *rel, int hm, int own) {
  SyncRef r;
  memset(&r, 0, sizeof r);
  snprintf(r.url, sizeof r.url, "%s", url);
  snprintf(r.rel, sizeof r.rel, "%s", rel);
  snprintf(r.lang, sizeof r.lang, "eng");
  snprintf(r.from, sizeof r.from, "Test");
  r.hm = hm;
  r.own = own;
  return r;
}
static const char *FILE_NAME = "Film.2020.1080p.WEB-DL.x264-A";
/* the subtitle shown is "http://t/a<late>": the answer, and how far it moves it */
static SyncResult sync_(double late, int alone, const SyncRef *refs, int n) {
  static Cue x[LINES];
  static char txt[LINES][80];
  for (int i = 0; i < LINES; i++) {
    memset(&x[i], 0, sizeof x[i]);
    words(i, txt[i], sizeof txt[i]);
    x[i].s = at(i) + late;
    x[i].e = x[i].s + 1.8;
    x[i].t = txt[i];
  }
  SubQuery q;
  memset(&q, 0, sizeof q);
  snprintf(q.filename, sizeof q.filename, "%s", FILE_NAME);
  q.skipOpenSubtitles = 1;
  SyncResult r = { 0, 0, 1, 0, 0 };
  SubSync *j = subsync_start_ref(x, LINES, 300, &q, "http://t/shown", "eng", alone, refs, n);
  for (int i = 0; j && i < 3000 && !subsync_poll(j, &r); i++)
    nanosleep(&(struct timespec){ 0, 10000000 }, NULL);
  subsync_drop(j);
  return r;
}
static int left(SyncResult r) { /* not moved */
  return r.st != SYNC_OK || (fabs(r.d) < .05 && fabs(r.f - 1) < .001);
}
static int moved(SyncResult r, double d) {
  return r.st == SYNC_OK && fabs(r.d - d) < .1 && fabs(r.f - 1) < .001;
}
int main(void) {
  const char *OLD = "Film.2020.DVDRip.XviD-OLD";
  { /* the subtitle shown was found by this file's hash; the only other one is another release's, 6 s late */
    SyncRef l[] = { ref("http://t/shown", FILE_NAME, 1, 0), ref("http://t/a6", OLD, 0, 0) };
    CHECK(left(sync_(0, 1, l, 2)), "by itself: a subtitle found by the file's hash stays as it is");
    CHECK(moved(sync_(0, 0, l, 2), 6), "asked by the viewer: lined up with the other one, as before");
  }
  { /* carried by the stream */
    SyncRef l[] = { ref("http://t/shown", "", 0, 1), ref("http://t/a6", OLD, 0, 0) };
    CHECK(left(sync_(0, 1, l, 2)), "by itself: one the stream carries stays as it is");
  }
  { /* nothing known of the one shown, and one subtitle of another release */
    SyncRef l[] = { ref("http://t/shown", "", 0, 0), ref("http://t/a6", OLD, 0, 0) };
    CHECK(left(sync_(0, 1, l, 2)), "by itself: one subtitle of just any release moves nothing");
    SyncRef two[] = { l[0], l[1], ref("http://t/a6.1", "Film.2020.HDTV.x264-ZZ", 0, 0) };
    CHECK(moved(sync_(0, 1, two, 3), 6), "by itself: two that agree do");
  }
  { /* a long title: most of the name is alike, the release is not */
    FILE_NAME = "The.Grand.Budapest.Hotel.2014.1080p.BluRay.x264-SPARKS";
    const char *dvd = "The.Grand.Budapest.Hotel.2014.DVDRip.XviD-MAXSPEED";
    SyncRef l[] = { ref("http://t/shown", FILE_NAME, 0, 0), ref("http://t/a6", dvd, 0, 0),
                    ref("http://t/a6.1", "The.Grand.Budapest.Hotel.2014.HDTV.x264-ZZ", 0, 0) };
    CHECK(left(sync_(0, 1, l, 2)), "by itself: one named for this release stays, whatever another release's says");
    CHECK(left(sync_(0, 1, l, 3)), "by itself: also when two of them agree");
    l[0] = ref("http://t/shown", "", 0, 0);
    CHECK(left(sync_(0, 1, l, 2)), "by itself: the same title is not the same release");
    l[0] = ref("http://t/shown", dvd, 0, 0);
    l[1] = ref("http://t/a0", FILE_NAME, 0, 0);
    CHECK(moved(sync_(6, 1, l, 2), -6), "by itself: the other release's is put right by the one named for this one");
    FILE_NAME = "Film.2020.1080p.WEB-DL.x264-A";
  }
  { /* the stream carries a late one, and the hash finds a right one */
    SyncRef l[] = { ref("http://t/shown", "", 0, 1), ref("http://t/a0", OLD, 1, 0) };
    CHECK(moved(sync_(6, 1, l, 2), -6), "by itself: the stream's own is put right by one found by the hash");
  }
  { /* what the check is for: the one shown is late, and one made for this file tells */
    SyncRef l[] = { ref("http://t/shown", OLD, 0, 0), ref("http://t/a0", FILE_NAME, 1, 0) };
    CHECK(moved(sync_(6, 1, l, 2), -6), "by itself: a late one is put right by one found by the hash");
    l[1] = ref("http://t/a0", FILE_NAME, 0, 0);
    CHECK(moved(sync_(6, 1, l, 2), -6), "by itself: and by one named for this release");
  }
  puts(fails ? "FAILED" : "all passed");
  return fails != 0;
}

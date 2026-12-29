/* The reader of a Matroska file (core/mkvsubs.c) with a disc's subtitles in it: a film of ten minutes built here, with
   a text track and tracks of pictures stored plain, packed with zlib and with their first bytes left out (as remuxes
   have them), one that the index does not name (found by reading the film near the playhead, or as it passes on its way
   to the player), and one packed in a way nobody can read. Which are offered, what shows at a time (after a jump too),
   and how much of the file is asked for. */
#include "core/mkvsubs.h"
#include "core/net.h"
#include "core/pgs.h"
#include "make.h"
#include <stdio.h>
#include <pthread.h>
#include <time.h>
#include <zlib.h>

static int bad;
#define CHECK(c)                                    \
  do {                                              \
    if (!(c)) {                                     \
      printf("FAILED line %d: %s\n", __LINE__, #c); \
      bad++;                                        \
    }                                               \
  } while (0)
typedef struct {
  unsigned char *b;
  long n, cap;
} Buf;
static Buf film;
static long bytesAsked, reads;
static long long filmSays; /* the size the server gives, when not the film's own */
static int failNext;
static long cutAt; /* a read that passes here ends here, and the track cutN is chosen during the one after it */
static MkvSession *cutS;
static int cutN;
static pthread_mutex_t netMu = PTHREAD_MUTEX_INITIALIZER;
struct NetRange {
  int x;
};
NetRange *net_range_new(void) {
  return calloc(1, sizeof(NetRange));
}
void net_range_free(NetRange *r) {
  free(r);
}
void net_range_strict(NetRange *r, int on) {
  r->x = on;
}
void plat_thread_background(int level) {
  (void)level;
}
int net_range_get(NetRange *r, const char *url, long long start, long len, unsigned char **out, long *got,
                  long long *total, int *status, int timeoutMs) {
  (void)r;
  (void)url;
  (void)timeoutMs;
  *out = NULL;
  *got = 0;
  *total = filmSays ? filmSays : film.n;
  *status = 206;
  if (start < 0 || start >= film.n || len <= 0)
    return NR_HTTP;
  pthread_mutex_lock(&netMu);
  int fail = failNext > 0 && failNext--;
  long n = start + len > film.n ? (long)(film.n - start) : len;
  if (cutAt && start < cutAt && start + n > cutAt)
    n = (long)(cutAt - start);
  int choose = cutAt && start >= cutAt && start < cutAt + 64;
  if (choose)
    cutAt = 0;
  bytesAsked += fail ? 0 : n;
  reads++;
  pthread_mutex_unlock(&netMu);
  if (choose)
    mkv_select(cutS, cutN);
  if (fail) {
    *status = 0;
    return NR_TIMEOUT;
  }
  *out = malloc((size_t)n);
  memcpy(*out, film.b + start, (size_t)n);
  *got = n;
  return NR_OK;
}
static void asked(long *b, long *r) { /* since the last time */
  pthread_mutex_lock(&netMu);
  *b = bytesAsked;
  *r = reads;
  bytesAsked = reads = 0;
  pthread_mutex_unlock(&netMu);
}

/* ---- the file ---- */
static void put(Buf *o, const void *q, long n) {
  if (o->n + n > o->cap) {
    o->cap = (o->n + n) * 2 + 1024;
    o->b = realloc(o->b, (size_t)o->cap);
  }
  if (n)
    memcpy(o->b + o->n, q, (size_t)n);
  o->n += n;
}
static void head(Buf *o, unsigned id, long size) {
  unsigned char t[12];
  int l = id > 0xFFFFFF ? 4 : id > 0xFFFF ? 3 : id > 0xFF ? 2 : 1, n = 0;
  while (l--)
    t[n++] = (unsigned char)(id >> (8 * l));
  t[n++] = 0x01;
  for (int i = 6; i >= 0; i--)
    t[n++] = (unsigned char)((unsigned long long)size >> (8 * i));
  put(o, t, n);
}
static void el(Buf *o, unsigned id, Buf *body) {
  head(o, id, body->n);
  put(o, body->b, body->n);
  free(body->b);
  *body = (Buf){ 0 };
}
static void num(Buf *o, unsigned id, unsigned long long v) {
  unsigned char t[8];
  for (int i = 0; i < 8; i++)
    t[i] = (unsigned char)(v >> (8 * (7 - i)));
  head(o, id, 8);
  put(o, t, 8);
}
static void str(Buf *o, unsigned id, const char *v) {
  head(o, id, (long)strlen(v));
  put(o, v, (long)strlen(v));
}
enum { PLAIN = 2, ZLIB, STRIPPED, NOINDEX, ODDPACK, TEXT, NTRACK = TEXT };
#define DUR 600
#define STEP 4 /* a picture every 4 s, for 2.5 s */
#define W 900
#define H 120
static unsigned char px[W * H];
static Seg seg;
/* the picture k: every fourth goes on with its epoch: only a new place for the picture before it */
static void set_of(int k) {
  Place a = { 1, 500 + k, k % 3 ? 900 : 60, 0, 0, 0, 0, 0 };
  static const unsigned char PAL[2][5] = { { 1, 235, 128, 128, 255 }, { 2, 16, 128, 128, 255 } };
  seg.n = 0;
  composition(&seg, 1920, 1080, k % 4 == 3 ? NORMAL : EPOCH, 0, 0, 1, &a);
  window(&seg, a.x, a.y, W, H);
  if (k % 4 != 3) {
    colours(&seg, 0, 2, PAL);
    for (int i = 0; i < W * H; i++) /* letters' worth of runs */
      px[i] = (unsigned char)((i % W * 7 + i / W * 13 + k) % 60 < 20 ? 1 + (i / 3 + k) % 2 : 0);
    object(&seg, 1, px, W, H, 65000);
  }
  end(&seg);
}
static void clear_set(void) {
  seg.n = 0;
  composition(&seg, 1920, 1080, NORMAL, 0, 0, 0, NULL);
  window(&seg, 0, 0, W, H);
  end(&seg);
}
static long trackBytes; /* the plain track's */
static int bareText;     /* the index does not name the text track either */
static long clusterAt[DUR / 2]; /* where each Cluster begins in the file */
static void block(Buf *cl, Buf *cues, long clAt, long clData, int track, int ms, int rel, const unsigned char *d,
                  long n) {
  Buf b = { 0 };
  unsigned char h[4] = { (unsigned char)(0x80 | track), (unsigned char)(rel >> 8), (unsigned char)rel, 0 };
  put(&b, h, 4);
  put(&b, d, n);
  if (track > 1 && track != NOINDEX && !(track == TEXT && bareText)) {
    Buf pt = { 0 }, ps = { 0 };
    num(&pt, 0xB3, (unsigned)(ms + rel));
    num(&ps, 0xF7, (unsigned)track);
    num(&ps, 0xF1, (unsigned long long)clAt);
    num(&ps, 0xF0, (unsigned long long)(cl->n - clData));
    el(&pt, 0xB7, &ps);
    el(cues, 0xBB, &pt);
  }
  if (track == 1)
    el(cl, 0xA3, &b);
  else {
    Buf g = { 0 };
    el(&g, 0xA1, &b);
    el(cl, 0xA0, &g);
  }
}
static void pictures(Buf *cl, Buf *cues, long clAt, int ms, int rel) {
  static unsigned char z[1 << 20];
  uLongf zn = sizeof z;
  block(cl, cues, clAt, 0, PLAIN, ms, rel, seg.b, seg.n);
  trackBytes += seg.n;
  compress(z, &zn, seg.b, (uLong)seg.n);
  block(cl, cues, clAt, 0, ZLIB, ms, rel, z, (long)zn);
  block(cl, cues, clAt, 0, STRIPPED, ms, rel, seg.b + 1, seg.n - 1); /* (every block begins with a composition) */
  block(cl, cues, clAt, 0, NOINDEX, ms, rel, seg.b, seg.n);
  block(cl, cues, clAt, 0, ODDPACK, ms, rel, seg.b, seg.n);
}
static void build(int text) { /* 2: a text track the index does not name */
  Buf body = { 0 }, info = { 0 }, tracks = { 0 }, cues = { 0 }, eh = { 0 };
  static const char *const LANG[] = { "", "", "eng", "pol", "ger", "fre", "ita", "spa" };
  static unsigned char video[60000];
  bareText = text == 2;
  num(&info, 0x2AD7B1, 1000000);
  head(&info, 0x4489, 4); /* the length, 600000 ms as a float */
  put(&info, "\x49\x12\x7C\x00", 4);
  for (int t = 1; t <= (text ? TEXT : ODDPACK); t++) {
    Buf e = { 0 };
    num(&e, 0xD7, (unsigned)t);
    num(&e, 0x83, t == 1 ? 1 : 17);
    str(&e, 0x86, t == 1 ? "V_MPEGH/ISO/HEVC" : t == TEXT ? "S_TEXT/UTF8" : "S_HDMV/PGS");
    if (t > 1)
      str(&e, 0x22B59C, LANG[t]);
    if (t == ZLIB || t == STRIPPED || t == ODDPACK) {
      Buf c = { 0 }, en = { 0 }, ens = { 0 };
      num(&c, 0x4254, t == ZLIB ? 0 : t == STRIPPED ? 3 : 1);
      if (t == STRIPPED) {
        head(&c, 0x4255, 1);
        put(&c, "\x16", 1);
      }
      el(&en, 0x5034, &c);
      el(&ens, 0x6240, &en);
      el(&e, 0x6D80, &ens);
    }
    el(&tracks, 0xAE, &e);
  }
  /* the index's place comes first, in a SeekHead: its own size is always the same */
  long cuesAt = 0;
  for (int pass = 0; pass < 2; pass++) {
    body.n = cues.n = trackBytes = 0;
    Buf sh = { 0 }, sk = { 0 }, i2 = { 0 }, t2 = { 0 };
    head(&sk, 0x53AB, 4);
    put(&sk, "\x1C\x53\xBB\x6B", 4);
    num(&sk, 0x53AC, (unsigned long long)cuesAt);
    el(&sh, 0x4DBB, &sk);
    el(&body, 0x114D9B74, &sh);
    put(&i2, info.b, info.n);
    put(&t2, tracks.b, tracks.n);
    el(&body, 0x1549A966, &i2);
    el(&body, 0x1654AE6B, &t2);
    for (int c = 0; c < DUR / 2; c++) { /* a Cluster holds 2 s */
      Buf cl = { 0 };
      long at = clusterAt[c] = body.n;
      num(&cl, 0xE7, (unsigned)c * 2000);
      for (int f = 0; f < 4; f++) {
        block(&cl, &cues, at, 0, 1, c * 2000, f * 500, video, sizeof video);
        if (c * 2 % STEP == 0 && f == 1) { /* k * 4 + 0.5 s */
          set_of(c * 2 / STEP);
          pictures(&cl, &cues, at, c * 2000, 500);
          if (text)
            block(&cl, &cues, at, 0, TEXT, c * 2000, 500, (const unsigned char *)"Hello", 5);
        }
        if (c * 2 % STEP == 2 && f == 2) { /* k * 4 + 3 s */
          clear_set();
          pictures(&cl, &cues, at, c * 2000, 1000);
        }
      }
      el(&body, 0x1F43B675, &cl);
    }
    cuesAt = body.n;
    el(&body, 0x1C53BB6B, &cues);
  }
  film.n = 0;
  str(&eh, 0x4282, "matroska");
  el(&film, 0x1A45DFA3, &eh);
  for (int c = 0; c < DUR / 2; c++)
    clusterAt[c] += film.n + 12; /* (the Segment's header) */
  el(&film, 0x18538067, &body);
  free(info.b);
  free(tracks.b);
}

/* ---- asking ---- */
static void ms_sleep(int ms) {
  struct timespec t = { ms / 1000, ms % 1000 * 1000000L };
  nanosleep(&t, NULL);
}
static int until_ready(MkvSession *s, int n) {
  for (int i = 0; i < 600; i++) {
    int st = mkv_track_status(s, n);
    if (st)
      return st;
    ms_sleep(10);
  }
  return 0;
}
static PgsPicture pic;
/* what a fresh decoder shows for track n at t: 1 a picture, 0 none, -1 not read */
static int shows(MkvSession *s, int n, double t, MkvPictureAt *at) {
  free(pic.rgba);
  pic = (PgsPicture){ 0 };
  if (mkv_picture_at(s, n, t, at) != 1)
    return -1;
  PgsDec *d = pgs_new();
  for (int i = at->from; at->i >= 0 && i <= at->i; i++) {
    long len;
    unsigned char *b = mkv_picture_block(s, n, i, &len);
    CHECK(b != NULL);
    if (b)
      pgs_feed(d, b, len);
    free(b);
  }
  int r = pgs_picture(d, 0, &pic);
  pgs_free(d);
  return r;
}
static int right(int k) { /* pic is picture k */
  return pic.n == 1 && pic.part[0].x >= 500 + k && pic.part[0].x < 520 + k && pic.part[0].y / 100 == (k % 3 ? 9 : 0) &&
         pic.w > W - 60;
}
static void test_tracks(void) {
  build(1);
  MkvSession *s = mkv_open("http://t/film.mkv", 101, 0);
  MkvTrack t[16];
  int n = 0;
  for (int i = 0; i < 300 && mkv_state(s) != MKV_HARVESTING; i++)
    ms_sleep(10);
  n = mkv_tracks(s, t, 16);
  CHECK(n == 6);
  static const int WANT[] = { 1, 1, 1, 2, 0, 0 };
  for (int i = 0; i < n; i++)
    CHECK(t[i].picture == WANT[i] && t[i].text == (i == 5));
  CHECK(until_ready(s, 5) == 1); /* the text is read as ever */
  long b, r = 1;
  for (int i = 0; i < 12 && r; i++) { /* (until the text around the playhead is all read) */
    ms_sleep(i ? 1100 : 0);
    asked(&b, &r);
  }
  CHECK(r == 0);
  MkvPictureAt at;
  CHECK(mkv_picture_at(s, 0, 101, &at) == -1 && mkv_track_status(s, 0) == -1); /* no track of pictures unless chosen */
  for (int k = 0; k < 3; k++) {
    mkv_set_pos(s, 101, 90);
    mkv_select(s, k);
    CHECK(until_ready(s, k) == 1);
    CHECK(shows(s, k, 101, &at) == 1 && right(25) && at.s == 100.5 && at.e == 103);
    CHECK(shows(s, k, 103.2, &at) == 0 && at.s == 103 && at.e == 104.5);
    CHECK(mkv_picture_at(s, (k + 1) % 3, 101, &at) == -1);
  }
  mkv_select(s, -1);
  ms_sleep(200);
  asked(&b, &r);
  ms_sleep(400);
  asked(&b, &r);
  CHECK(r == 0); /* none chosen: nothing is read */
  mkv_close(s);
}
static void test_jump_and_cost(void) {
  MkvSession *s = mkv_open("http://t/film.mkv", 0, 0);
  MkvPictureAt at;
  mkv_select(s, 0); /* (chosen before the index is read) */
  CHECK(until_ready(s, 0) == 1);
  CHECK(shows(s, 0, 0.2, &at) == 0 && at.i == -1 && at.e == 0.5);
  /* a jump to a set that only moves the picture of the one before: both are read */
  failNext = 1; /* (a read that fails is made again) */
  mkv_set_pos(s, 31 * STEP + 1, 90);
  CHECK(mkv_picture_at(s, 0, 31 * STEP + 1, &at) == 0 && at.s == 31 * STEP + .5); /* known, not read */
  CHECK(until_ready(s, 0) == 1);
  CHECK(shows(s, 0, 31 * STEP + 1, &at) == 1 && right(31) && at.from < at.i);
  /* all that a stretch of the film takes: 40 s ahead, ten pictures and what clears them */
  mkv_set_pos(s, 400.2, 90);
  long b, r;
  asked(&b, &r);
  for (int i = 0; i < 800 && mkv_picture_at(s, 0, 439, &at) != 1; i++)
    ms_sleep(10);
  ms_sleep(1500);
  asked(&b, &r);
  CHECK(shows(s, 0, 437, &at) == 1 && right(109));
  CHECK(mkv_picture_at(s, 0, 460, &at) == 0); /* no further */
  /* a large subtitle delay: what is read is around the place it shows, both ways */
  static const double DELAY[] = { 60, -60 };
  for (int k = 0; k < 2; k++) {
    mkv_picture_delay(s, DELAY[k]);
    CHECK(until_ready(s, 0) == 1);
    for (int i = 0; i < 800 && mkv_picture_at(s, 0, 400.2 - DELAY[k] + 10, &at) != 1; i++)
      ms_sleep(10);
    CHECK(mkv_picture_at(s, 0, 400.2 - DELAY[k], &at) == 1 && mkv_picture_at(s, 0, 400.2 - DELAY[k] + 10, &at) == 1);
  }
  mkv_picture_delay(s, 0);
  double track = (double)trackBytes / DUR * 40;
  printf("40 s of film: %ld KB in %ld reads; the track itself has %.0f KB there, the film %ld KB\n", b / 1024, r,
         track / 1024, film.n / DUR * 40 / 1024);
  CHECK(b < track * 1.6 + 60000 && r <= 45);
  mkv_close(s);
}
static void
test_pictures_only(void) { /* the file has no text track: it is read all the same, unless nothing is to be had */
  build(0);
  MkvSession *s = mkv_open("http://t/film.mkv", 10, 0);
  mkv_select(s, 1);
  CHECK(until_ready(s, 1) == 1 && mkv_state(s) == MKV_HARVESTING);
  MkvPictureAt at;
  CHECK(shows(s, 1, 9, &at) == 1 && right(2));
  mkv_close(s);
  /* the index gone (its ID damaged): the tracks are read without it */
  for (long i = film.n - 1; i > 0; i--)
    if (!memcmp(film.b + i, "\x1C\x53\xBB\x6B\x01", 5)) {
      film.b[i + 3] = 0x6A;
      break;
    }
  s = mkv_open("http://t/film.mkv", 201, 0);
  mkv_select(s, 2);
  CHECK(until_ready(s, 2) == 1 && mkv_state(s) == MKV_HARVESTING);
  CHECK(shows(s, 2, 201, &at) == 1 && right(50));
  mkv_close(s);
}
static int until_shows(MkvSession *s, int n, double t, MkvPictureAt *at) {
  int r = -1;
  for (int i = 0; i < 800 && r < 0; i++) {
    mkv_set_pos(s, t, 90);
    r = shows(s, n, t, at);
    if (r < 0)
      ms_sleep(10);
  }
  return r;
}
static void test_low_buffer(void) { /* the film is not read a second time while the player has little of it */
  enum { N = NOINDEX - 2 };
  MkvSession *s = mkv_open("http://t/film.mkv", 101, 0);
  MkvPictureAt at;
  long b, r;
  CHECK(until_ready(s, 5) == 1);
  mkv_set_pos(s, 101, 2);
  ms_sleep(1500);
  asked(&b, &r);
  mkv_select(s, N);
  ms_sleep(1500);
  asked(&b, &r);
  CHECK(b < 100000 && mkv_track_status(s, N) == 0); /* (the text track is still read by its index) */
  mkv_set_pos(s, 101, 8);
  CHECK(until_ready(s, N) == 1 && shows(s, N, 101, &at) == 1 && right(25));
  mkv_close(s);
  filmSays = 8000000LL * DUR; /* a film at 64 Mbit/s: a player that holds 30 MB never has 5 s of it */
  s = mkv_open("http://t/heavy.mkv", 101, 0);
  CHECK(until_ready(s, 5) == 1);
  mkv_set_pos(s, 101, 1);
  mkv_select(s, N);
  ms_sleep(5000); /* (the lines of text come first) */
  CHECK(mkv_track_status(s, N) == 0);
  mkv_set_pos(s, 101, 3.4);
  CHECK(until_ready(s, N) == 1 && shows(s, N, 101, &at) == 1 && right(25));
  mkv_close(s);
  filmSays = 0;
  s = mkv_open("http://t/film.mkv", 101, 1); /* P2P: a film that waits for its pieces has no buffer to say */
  CHECK(until_ready(s, 5) == 1);
  mkv_set_pos(s, 101, 40);
  mkv_set_pos(s, 101, -1);
  mkv_select(s, N);
  ms_sleep(5000); /* (the lines of text come first) */
  CHECK(mkv_track_status(s, N) == 0);
  mkv_set_pos(s, 101, 40);
  CHECK(until_ready(s, N) == 1 && shows(s, N, 101, &at) == 1 && right(25));
  mkv_close(s);
  s = mkv_open("http://t/film.mkv", 101, 1); /* a player that never says: read as ever */
  mkv_set_pos(s, 101, -1);
  mkv_select(s, N);
  CHECK(until_ready(s, N) == 1);
  mkv_close(s);
}
static void test_chosen_midway(void) { /* the track is chosen with half a Cluster read for a line of text */
  enum { N = NOINDEX - 2 };
  MkvPictureAt at;
  build(2);
  cutN = N;
  cutAt = clusterAt[26 * STEP / 2 + 1] - 8; /* (after the picture, in the Cluster's last block) */
  MkvSession *s = cutS = mkv_open("http://t/film.mkv", 101, 0);
  mkv_set_pos(s, 101, 90);
  CHECK(until_ready(s, N) == 1);
  CHECK(cutAt == 0);
  for (int k = 25; k < 28; k++)
    CHECK(until_shows(s, N, k * STEP + 1, &at) == 1 && right(k));
  mkv_close(s);
}
static void test_unindexed(void) { /* a track the index does not name */
  enum { N = NOINDEX - 2 };
  build(1);
  MkvSession *s = mkv_open("http://t/film.mkv", 101, 0);
  MkvPictureAt at;
  long b, r = 1;
  CHECK(until_ready(s, 5) == 1);
  for (int i = 0; i < 12 && r; i++) {
    ms_sleep(i ? 1100 : 0);
    asked(&b, &r);
  }
  CHECK(r == 0); /* not chosen: the film is not read for it */
  mkv_select(s, N);
  CHECK(until_ready(s, N) == 1);
  CHECK(shows(s, N, 101, &at) == 1 && right(25) && at.s == 100.5 && at.e == 103);
  CHECK(until_shows(s, N, 103.2, &at) == 0 && at.s == 103);
  CHECK(until_shows(s, N, 105, &at) == 1 && right(26));
  CHECK(until_shows(s, N, 125, &at) == 1 && right(31) && at.from < at.i); /* the picture before it, moved */
  int was = at.i;
  /* far back, then on again: nothing of another place shows, and no number is used for two blocks */
  mkv_set_pos(s, 21, 90);
  CHECK(mkv_picture_at(s, N, 21, &at) == 0);
  CHECK(until_shows(s, N, 21, &at) == 1 && right(5) && at.i != was);
  CHECK(until_shows(s, N, 23.4, &at) == 0);
  asked(&b, &r);
  CHECK(until_shows(s, N, 125, &at) == 1 && right(31) && at.i != was);
  CHECK(until_shows(s, N, 117, &at) == 1 && right(29)); /* a short jump back, to before that place */
  /* a while of watching: what is read is about the film itself, once */
  for (int t = 118; t < 169; t++) {
    mkv_set_pos(s, t, 90);
    ms_sleep(30);
  }
  CHECK(until_shows(s, N, 169, &at) == 1 && right(42));
  asked(&b, &r);
  double part = (double)film.n / DUR * (180 - 113);
  printf("no index: %ld KB in %ld reads, the film has %.0f KB there\n", b / 1024, r, part / 1024);
  CHECK(b < part * 1.5 + 4e6);
  /* another track and back, paused */
  mkv_set_pos(s, 169, 90);
  mkv_select(s, 0);
  CHECK(until_ready(s, 0) == 1 && shows(s, 0, 169, &at) == 1 && right(42));
  mkv_select(s, N);
  CHECK(until_ready(s, N) == 1 && shows(s, N, 169, &at) == 1 && right(42));
  /* the end of the film, and back a little from it */
  CHECK(until_shows(s, N, 597, &at) == 1 && right(149));
  mkv_close(s);
  s = mkv_open("http://t/film.mkv", 597, 0);
  mkv_select(s, N);
  CHECK(until_shows(s, N, 597, &at) == 1 && right(149));
  ms_sleep(1500);
  CHECK(until_shows(s, N, 581, &at) == 1 && right(145));
  mkv_close(s);
}
/* ---- the film passing on its way to the player ---- */
static unsigned long long ps = 7;
static long some(long n) {
  ps = ps * 6364136223846793005ULL + 1442695040888963407ULL;
  return (long)((ps >> 33) % (unsigned long long)n);
}
static void passes(MkvSession *s, unsigned conn, long from, long to, int over) {
  if (to > film.n)
    to = film.n;
  for (long at = from, n; at < to; at += n) {
    n = 1 + some(some(4) ? 30000 : 20);
    if (n > to - at)
      n = to - at;
    unsigned char *c = malloc((size_t)n); /* (a piece of its own size: nothing past it may be looked at) */
    memcpy(c, film.b + at, (size_t)n);
    mkv_passed(s, conn, at, c, (size_t)n);
    free(c);
  }
  if (over)
    mkv_passed(s, conn, to, NULL, 0);
}
static int soon(MkvSession *s, int n, double t, MkvPictureAt *at) { /* as shows, once the reader has looked */
  int r = -1;
  for (int i = 0; i < 100 && r < 0; i++) {
    r = shows(s, n, t, at);
    if (r < 0)
      ms_sleep(10);
  }
  return r;
}
static long read_since(void) {
  long b, r;
  asked(&b, &r);
  return b;
}
static void test_passing(void) {
  enum { N = NOINDEX - 2 };
  build(0);
  MkvSession *s = mkv_open("http://t/film.mkv", 0, 0);
  MkvPictureAt at;
  /* the start: the film passes from its first byte, the track is chosen a little later */
  mkv_passed(s, 0, 0, NULL, 0);
  passes(s, 1, 0, clusterAt[5] + 1000, 0); /* 10 s */
  for (int i = 0; i < 300 && mkv_state(s) != MKV_HARVESTING; i++)
    ms_sleep(10);
  read_since();
  mkv_set_pos(s, 0, 3);
  mkv_select(s, N);
  CHECK(soon(s, N, 0.7, &at) == 1 && right(0) && at.s == 0.5);
  CHECK(soon(s, N, 8.7, &at) == 1 && right(2));
  CHECK(mkv_track_status(s, N) == 1);
  CHECK(mkv_picture_at(s, N, 12, &at) == 0); /* (not that far yet) */
  /* on: a picture is there as soon as it has passed, in the middle of its Cluster (12 to 14 s) too */
  passes(s, 1, clusterAt[5] + 1000, clusterAt[6] + 200000, 0);
  CHECK(soon(s, N, 12, &at) == 0);
  passes(s, 1, clusterAt[6] + 200000, clusterAt[30], 0);
  for (int t = 1; t < 56; t++) {
    mkv_set_pos(s, t, 6);
    ms_sleep(20);
  }
  CHECK(soon(s, N, 48.6, &at) == 1 && right(12) && soon(s, N, 51.2, &at) == 0);
  /* paused, all of it held by the player: nothing is read meanwhile */
  mkv_set_pos(s, 55, 6);
  ms_sleep(4500);
  CHECK(read_since() == 0);
  /* another language, and back: both have passed already (the index names this one, so it is read by it) */
  mkv_select(s, 0);
  CHECK(until_ready(s, 0) == 1);
  mkv_select(s, N);
  CHECK(soon(s, N, 56.7, &at) == 1 && right(14));
  read_since();
  /* a jump: a new request, which begins at a Cluster; the old one breaks off */
  mkv_set_pos(s, 301, 0);
  mkv_passed(s, 1, clusterAt[30], NULL, 0);
  passes(s, 2, clusterAt[150], clusterAt[156], 0);
  CHECK(soon(s, N, 305, &at) == 1 && right(76) && soon(s, N, 309, &at) == 1 && right(77));
  CHECK(soon(s, N, 301, &at) == 0); /* (it goes on with the picture before it, which nobody has: none, not another) */
  /* back a little: known */
  mkv_set_pos(s, 304.6, 8);
  CHECK(soon(s, N, 304.7, &at) == 1 && right(76));
  /* a request that breaks off, and one that goes on right there */
  passes(s, 2, clusterAt[156], clusterAt[157] + 77777, 1);
  passes(s, 3, clusterAt[157] + 77777, clusterAt[160] + 5, 0);
  CHECK(soon(s, N, 317.2, &at) == 1 && right(79));
  CHECK(read_since() == 0);
  /* one that goes on elsewhere, in the middle of a Cluster: only what was passed over is read, once the film is near */
  mkv_passed(s, 3, clusterAt[160] + 5, NULL, 0);
  passes(s, 4, clusterAt[162] + 100, clusterAt[170], 0);
  for (int t = 301; t < 314; t++) {
    mkv_set_pos(s, t, 9);
    ms_sleep(20);
  }
  mkv_set_pos(s, 313, 9);
  ms_sleep(300);
  CHECK(read_since() == 0); /* (not yet) */
  for (int i = 0; i < 800 && mkv_picture_at(s, N, 332, &at) != 1; i++) {
    mkv_set_pos(s, 319.5, 9);
    ms_sleep(10);
  }
  CHECK(soon(s, N, 320.8, &at) == 1 && right(80) && soon(s, N, 324.8, &at) == 1 && right(81));
  CHECK(soon(s, N, 332.6, &at) == 1 && right(83));
  long got = read_since();
  printf("passing: %ld KB read again for %ld KB passed over\n", got / 1024, (clusterAt[163] - clusterAt[160]) / 1024);
  CHECK(got <= clusterAt[163] - clusterAt[160] + 1024);
  mkv_close(s);
  /* the player stops reading this way: the film is read here again */
  s = mkv_open("http://t/film.mkv", 100, 0);
  mkv_passed(s, 0, 0, NULL, 0);
  mkv_select(s, N);
  CHECK(until_shows(s, N, 101, &at) == 1 && right(25));
  mkv_close(s);
}
static void test_damaged(void) { /* bytes changed at random: anything may show, nothing may break */
  unsigned long long rs = 3;
  for (int it = 0; it < 60; it++) {
    long at[40];
    unsigned char was[40];
    int n = 0;
    MkvSession *s;
    for (rs = rs * 6364136223846793005ULL + 1; n < 40; n++) {
      rs = rs * 6364136223846793005ULL + 1442695040888963407ULL;
      long r = (long)(rs >> 34), indexAt = film.n - 150000;
      at[n] = n % 10 == 0 ? r % 1500 : n % 2 ? indexAt + r % 150000 : r % film.n;
      was[n] = film.b[at[n]];
    }
    for (int i = 0; i < n; i++)
      if (it % 3 || i % 10)
        film.b[at[i]] = (unsigned char)(rs >> (i + 8));
    s = mkv_open("http://t/film.mkv", it * 9, 0);
    mkv_select(s, it % 5);
    for (int i = 0; i < 12; i++) {
      MkvPictureAt o;
      ms_sleep(5);
      if (it % 2) { /* (and it passes, from a place of no meaning every third time) */
        long from = i == 0 ? 0 : i % 3 ? clusterAt[(it * 9 + i % 4 * 31) / 2 % (DUR / 2)] : some(film.n);
        passes(s, (unsigned)i + 1, from, from + some(1500000), i % 2);
      }
      mkv_set_pos(s, it * 9 + i % 4 * 31, i % 3 ? 40 : -1);
      if (i == 6)
        mkv_select(s, (it + 1) % 5);
      if (mkv_picture_at(s, (it + i / 6) % 5, it * 9 + i % 4 * 31, &o) == 1 && o.i >= 0) {
        PgsDec *d = pgs_new();
        for (int k = o.from; k <= o.i; k++) {
          long len = 0;
          unsigned char *b = mkv_picture_block(s, (it + i / 6) % 5, k, &len);
          if (b)
            pgs_feed(d, b, len);
          free(b);
        }
        free(pic.rgba);
        pgs_picture(d, 0, &pic);
        pgs_free(d);
      }
      mkv_track_status(s, it % 5);
    }
    mkv_close(s);
    ms_sleep(20);
    while (n--) /* (the last first: a place may be there twice) */
      film.b[at[n]] = was[n];
  }
}
int main(void) {
  test_tracks();
  test_jump_and_cost();
  test_damaged();
  test_passing();
  build(1);
  test_unindexed();
  test_low_buffer();
  test_chosen_midway();
  test_pictures_only();
  ms_sleep(300); /* (the sessions' threads end) */
  free(pic.rgba);
  free(film.b);
  if (bad)
    return 1;
  puts("pgs in a file: all passed");
  return 0;
}

/* A DVD's pictures and television's (core/picsub.h): each decoder on its own, both in a small Matroska file opened as
   the player does (core/mkvsubs.h), and bytes changed at random, which must never read or write where it may not
   (SB_ASAN=1) */
#include "core/mkvsubs.h"
#include "core/net.h"
#include "core/picsub.h"
#include "pictures.h"
#include <time.h>
#include <unistd.h>

static int bad;
#define CHECK(c)                                    \
  do {                                              \
    if (!(c)) {                                     \
      printf("FAILED line %d: %s\n", __LINE__, #c); \
      bad++;                                        \
    }                                               \
  } while (0)
static Buf film;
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
  (void)r, (void)url, (void)timeoutMs;
  *out = NULL;
  *got = 0;
  *total = film.n;
  *status = 206;
  if (start < 0 || start >= film.n || len <= 0)
    return NR_HTTP;
  long n = start + len > film.n ? (long)(film.n - start) : len;
  *out = malloc((size_t)n);
  memcpy(*out, film.b + start, (size_t)n);
  *got = n;
  return NR_OK;
}
/* the picture's one part, and the colour of its first and last point */
static int is(const PgsPicture *q, int x, int y, int w, int h, uint32_t rgb) {
  if (q->n != 1 || q->part[0].x != x || q->part[0].y != y || q->w != w || q->h != h)
    return 0;
  for (int i = 0; i < 2; i++) {
    const u8 *p = q->rgba + (i ? ((long)w * h - 1) * 4 : 0);
    if (abs(p[0] - (int)(rgb >> 16)) > 5 || abs(p[1] - (int)(rgb >> 8 & 255)) > 5 || abs(p[2] - (int)(rgb & 255)) > 5 ||
        p[3] != 255)
      return 0;
  }
  return 1;
}
static const char IDX[] = "size: 720x480\npalette: 000000, 101010, 202020, 3060c0, 404040\n";
/* a line that comes or goes in steps, ALPHA one after the other, stopped after the last */
static void spu_fade(Buf *o, const u8 *alpha, int n) {
  Buf d = { 0 };
  BYTES(&d, 0, 0, 0, 0, 0x13, 0x00, 0x00, 0x13, 0x00, 0x00); /* (as in spu) */
  int cmd = (int)d.n;
  d.b[3] = (u8)cmd;
  for (int i = 0; i <= n; i++) {
    num(&d, (unsigned)i * 20, 2);
    long next = d.n;
    num(&d, 0, 2);
    if (!i)
      BYTES(&d, 1, 3, 0x32, 0x10, 5, 40 >> 4, (40 & 15) << 4 | 47 >> 8, 47, 50 >> 4, (50 & 15) << 4 | 51 >> 8, 51, 6, 0,
            4, 0, 7);
    if (i < n)
      BYTES(&d, 4, (u8)(alpha[i] * 17), (u8)(alpha[i] << 4), 0xff);
    else
      BYTES(&d, 2, 0xff);
    long to = i < n ? d.n : next - 2; /* (the last one names itself) */
    d.b[next] = (u8)(to >> 8), d.b[next + 1] = (u8)to;
  }
  d.b[0] = (u8)(d.n >> 8), d.b[1] = (u8)d.n;
  add(o, d.b, d.n);
  free(d.b);
}
static void fades(void) {
  static const u8 STEPS[2][5] = { { 15, 10, 5, 1, 0 }, { 1, 5, 10, 15, 15 } }; /* out, in */
  for (int i = 0; i < 2; i++) {
    Buf b = { 0 };
    PgsPicture q;
    spu_fade(&b, STEPS[i], 5);
    PicDec *d = picdec_new(PICSUB_VOB, (const u8 *)IDX, (long)strlen(IDX));
    picdec_feed(d, b.b, b.n);
    CHECK(picdec_picture(d, &q) == 1 && is(&q, 40, 50, 4, 2, 0x3060c0)); /* (not see-through) */
    free(q.rgba);
    picdec_free(d);
    free(b.b);
  }
}
static void decoders(void) {
  Buf b = { 0 };
  PgsPicture q;
  int objects;
  double hold;
  spu(&b, 250);
  CHECK(picsub_peek(PICSUB_VOB, NULL, 0, b.b, b.n, &objects, &hold) == 1 && objects && hold > 2.4 && hold < 2.6);
  PicDec *d = picdec_new(PICSUB_VOB, (const u8 *)IDX, (long)strlen(IDX));
  CHECK(picdec_picture(d, &q) == 0);
  picdec_feed(d, b.b, b.n);
  CHECK(picdec_picture(d, &q) == 1 && is(&q, 40, 50, 4, 2, 0x3060c0) && q.fw == 720 && q.fh == 480);
  free(q.rgba);
  picdec_reset(d);
  CHECK(picdec_picture(d, &q) == 0);
  picdec_free(d);
  b.n = 0;
  dvb_shows(&b, 1, 5);
  static const u8 PAGE1[] = { 0, 1, 0, 1 }, PAGE2[] = { 0, 2, 0, 2 };
  CHECK(picsub_peek(PICSUB_DVB, PAGE1, 4, b.b, b.n, &objects, &hold) == 1 && objects == 1 && hold == 5);
  CHECK(picsub_peek(PICSUB_DVB, PAGE2, 4, b.b, b.n, &objects, &hold) == -1);
  d = picdec_new(PICSUB_DVB, PAGE1, 4);
  picdec_feed(d, b.b, b.n);
  CHECK(picdec_picture(d, &q) == 1 && is(&q, 100, 400, 4, 2, 0xff0000));
  free(q.rgba);
  b.n = 0;
  dvb_clears(&b, 1);
  picdec_feed(d, b.b, b.n);
  CHECK(picdec_picture(d, &q) == 0);
  picdec_free(d);
  d = picdec_new(PICSUB_DVB, PAGE2, 4); /* (the other language's) */
  b.n = 0;
  dvb_shows(&b, 1, 5);
  picdec_feed(d, b.b, b.n);
  CHECK(picdec_picture(d, &q) == 0);
  picdec_free(d);
  free(b.b);
}

/* ---- in a Matroska file ---- */
static void el(Buf *o, unsigned id, Buf *b) {
  num(o, id, id > 0xFFFFFF ? 4 : id > 0xFFFF ? 3 : id > 0xFF ? 2 : 1);
  num(o, 1ull << 56 | (unsigned long long)b->n, 8);
  add(o, b->b, b->n);
  b->n = 0;
}
static void el_num(Buf *o, unsigned id, unsigned long long v) {
  Buf b = { 0 };
  num(&b, v, 8);
  el(o, id, &b);
  free(b.b);
}
static void el_str(Buf *o, unsigned id, const void *v, long n) {
  Buf b = { 0 };
  add(&b, v, n);
  el(o, id, &b);
  free(b.b);
}
static void group(Buf *cl, int track, int ms, const Buf *d) { /* ms: how long it says it shows, 0 it does not */
  Buf b = { 0 }, g = { 0 };
  BYTES(&b, (u8)(0x80 | track), 0, 0, 0);
  add(&b, d->b, d->n);
  el(&g, 0xA1, &b);
  if (ms)
    el_num(&g, 0x9B, (unsigned)ms);
  el(cl, 0xA0, &g);
  free(b.b), free(g.b);
}
enum { SECS = 60 };
static void build(void) { /* every 10 s a picture in each: the DVD's ends by itself or as the file says */
  static u8 video[3000];
  Buf seg = { 0 }, x = { 0 }, all = { 0 };
  el_str(&x, 0x4282, "matroska", 8);
  film.n = 0;
  el(&film, 0x1A45DFA3, &x);
  el_num(&x, 0x2AD7B1, 1000000);
  el_str(&x, 0x4489, "\x47\x6A\x60\x00", 4); /* 60000 ms as a float */
  el(&seg, 0x1549A966, &x);
  static const u8 PAGE[] = { 0, 1, 0, 1 };
  for (int t = 1; t <= 3; t++) {
    static const char *const CODEC[] = { "V_MPEG2", "S_VOBSUB", "S_DVBSUB" };
    el_num(&x, 0xD7, (unsigned)t);
    el_num(&x, 0x83, t == 1 ? 1 : 17);
    el_str(&x, 0x86, CODEC[t - 1], (long)strlen(CODEC[t - 1]));
    if (t > 1)
      el_str(&x, 0x63A2, t == 2 ? (const void *)IDX : PAGE, t == 2 ? (long)strlen(IDX) : 4);
    el(&all, 0xAE, &x);
  }
  el(&seg, 0x1654AE6B, &all);
  for (int s = 0; s < SECS; s++) {
    Buf d = { 0 }, v = { 0 };
    el_num(&x, 0xE7, (unsigned)s * 1000);
    BYTES(&v, 0x81, 0, 0, 0x80);
    add(&v, video, sizeof video);
    el(&x, 0xA3, &v);
    if (s % 10 == 5) {
      spu(&d, s == 15 ? 0 : 300);
      group(&x, 2, s == 15 ? 1500 : 0, &d);
      d.n = 0;
      dvb_shows(&d, 1, 30);
      group(&x, 3, 0, &d);
    } else if (s % 10 == 8) {
      dvb_clears(&d, 1);
      group(&x, 3, 0, &d);
    }
    el(&seg, 0x1F43B675, &x);
    free(d.b), free(v.b);
  }
  el(&film, 0x18538067, &seg);
  free(seg.b), free(x.b), free(all.b);
}
/* track n at t, as ui/pgssubs.c asks for it: 1 a picture, 0 none, -1 it was not read in time */
static int shows(MkvSession *s, int n, double t, PgsPicture *q) {
  MkvPictureAt at;
  mkv_set_pos(s, t, 60);
  int r = 0;
  for (int i = 0; i < 1000 && (r = mkv_picture_at(s, n, t, &at)) != 1; i++)
    usleep(5000);
  if (r != 1)
    return -1;
  unsigned char *priv;
  long np;
  int kind = mkv_picture_kind(s, n, &priv, &np);
  PicDec *d = picdec_new(kind, priv, np);
  free(priv);
  for (int i = at.from; at.i >= 0 && i <= at.i; i++) {
    long len;
    unsigned char *b = mkv_picture_block(s, n, i, &len);
    if (b)
      picdec_feed(d, b, len);
    free(b);
  }
  r = picdec_picture(d, q);
  picdec_free(d);
  if (r == 1 && t >= at.shows) {
    free(q->rgba);
    r = 0;
  }
  return r;
}
static void in_a_film(void) {
  build();
  MkvSession *s = mkv_open("http://t/film.mkv", 0, 0);
  MkvTrack t[4];
  for (int i = 0; i < 600 && mkv_state(s) != MKV_HARVESTING; i++)
    usleep(5000);
  CHECK(mkv_tracks(s, t, 4) == 2 && t[0].picture == 2 && t[1].picture == 2 && !t[0].text);
  for (int n = 0; n < 2; n++) {
    static const struct {
      double at;
      int dvd, tv;
    } WANT[] = { { 2, 0, 0 }, { 6, 1, 1 }, { 9, 0, 0 }, { 16, 1, 1 }, { 17, 0, 1 }, { 46, 1, 1 }, { 26, 1, 1 } };
    mkv_select(s, n);
    for (unsigned i = 0; i < sizeof WANT / sizeof *WANT; i++) {
      PgsPicture q;
      int r = shows(s, n, WANT[i].at, &q), want = n ? WANT[i].tv : WANT[i].dvd;
      if (r != want)
        printf("track %d at %g: %d, not %d\n", n, WANT[i].at, r, want);
      CHECK(r == want);
      if (r == 1) {
        CHECK(n ? is(&q, 100, 400, 4, 2, 0xff0000) : is(&q, 40, 50, 4, 2, 0x3060c0));
        free(q.rgba);
      }
    }
  }
  mkv_close(s);
}
static unsigned seed = 1;
static unsigned rnd(void) {
  seed = seed * 1103515245u + 12345u;
  return seed >> 8;
}
static void damaged(int rounds) {
  Buf a[2] = { 0 };
  spu(&a[0], 100);
  dvb_shows(&a[1], 1, 5);
  for (int r = 0; r < rounds; r++) {
    int kind = r & 1 ? PICSUB_DVB : PICSUB_VOB, objects;
    const Buf *o = &a[r & 1];
    long n = 1 + (long)(rnd() % (unsigned)o->n);
    u8 *b = malloc((size_t)n);
    memcpy(b, o->b, (size_t)n);
    for (int k = (int)(rnd() % 8); k > 0; k--)
      b[rnd() % (unsigned)n] = (u8)(rnd() % 3 ? rnd() : 255);
    double hold;
    PgsPicture q;
    PicDec *d = picdec_new(kind, (const u8 *)"size: 1x9999\npalette: 1,zz", 26);
    picsub_peek(kind, NULL, 0, b, n, &objects, &hold);
    picdec_feed(d, b, n);
    picdec_feed(d, b, n / 2);
    if (picdec_picture(d, &q) == 1)
      free(q.rgba);
    picdec_free(d);
    free(b);
  }
  free(a[0].b), free(a[1].b);
}
/* a DVD's picture of 4 MB whose 9000 command lists each go on to its end: it is given up at once */
static void endless(void) {
  enum { N = 4 << 20 };
  u8 *b = malloc(N);
  memset(b, 0, N);
  for (int p = 7; p + 7 < N; p += 7) { /* seven bytes: a command with six more, in which the next list begins */
    int next = p + 8;
    b[p] = 5;
    b[p + 3] = (u8)(next < 65536 ? next >> 8 : 0);
    b[p + 4] = (u8)(next < 65536 ? next : 0);
  }
  b[2] = 0, b[3] = 8;
  int objects;
  double hold;
  clock_t from = clock();
  picsub_peek(PICSUB_VOB, NULL, 0, b, N, &objects, &hold);
  CHECK(!objects && clock() - from < CLOCKS_PER_SEC / 2);
  free(b);
}
int main(void) {
  decoders();
  fades();
  endless();
  in_a_film();
  damaged(20000);
  printf(bad ? "a DVD's and television's pictures: %d FAILED\n" : "a DVD's and television's pictures: all passed\n",
         bad);
  return bad != 0;
}

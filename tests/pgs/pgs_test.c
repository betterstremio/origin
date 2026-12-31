/* The decoder of a disc's subtitles (core/pgs.c) with sets built here: every kind of segment, objects in fragments, two
   at once, cut ones, forced ones, a palette changed alone, an epoch's reuse of its pictures; then sets cut short and
   damaged at random, which may show anything but must not crash, overrun or keep growing (run with SB_ASAN=1). */
#include "core/pgs.h"
#include "make.h"
#include <stdio.h>

static int bad;
#define CHECK(c)                                    \
  do {                                              \
    if (!(c)) {                                     \
      printf("FAILED line %d: %s\n", __LINE__, #c); \
      bad++;                                        \
    }                                               \
  } while (0)
/* 1 white, 2 black, 3 red (BT.709), 4 half see-through white; 0 and the rest see-through */
static const unsigned char PAL[4][5] = {
  { 1, 235, 128, 128, 255 }, { 2, 16, 128, 128, 255 }, { 3, 63, 240, 102, 255 }, { 4, 235, 128, 128, 128 }
};
static unsigned at(const PgsPicture *p, int x, int y) { /* 0xRRGGBBAA */
  const unsigned char *c = p->rgba + ((size_t)y * p->w + x) * 4;
  return (unsigned)c[0] << 24 | c[1] << 16 | c[2] << 8 | c[3];
}
static int near(unsigned a, unsigned b) {
  for (int i = 0; i < 32; i += 8)
    if (abs((int)(a >> i & 255) - (int)(b >> i & 255)) > 2)
      return 0;
  return 1;
}
static Seg s;
static PgsPicture p;
static int show(PgsDec *d, int forced) {
  free(p.rgba);
  int r = pgs_picture(d, forced, &p);
  return r;
}
static void feed(PgsDec *d) {
  pgs_feed(d, s.b, s.n);
  s.n = 0;
}
static unsigned long long rs = 7;
static unsigned rnd(void) {
  rs = rs * 6364136223846793005ULL + 1442695040888963407ULL;
  return (unsigned)(rs >> 33);
}

static void test_simple(void) {
  PgsDec *d = pgs_new();
  CHECK(show(d, 0) == 0); /* nothing yet */
  /* a 300 x 40 box: a frame of see-through pixels, white with a red line, runs of 1, 2, 3, 63, 64 and more */
  enum { W = 300, H = 40 };
  unsigned char px[W * H] = { 0 };
  for (int y = 5; y < H - 4; y++)
    for (int x = 10; x < W - 20; x++)
      px[y * W + x] = y == 10 ? 3 : x < 74 ? 1 : x < 76 ? 2 : x < 79 ? 4 : 1;
  px[6 * W + 100] = 2;
  Place a = { 7, 800, 900, 0, 0, 0, 0, 0 };
  composition(&s, 1920, 1080, EPOCH, 0, 0, 1, &a);
  window(&s, 800, 900, W, H);
  colours(&s, 0, 4, PAL);
  object(&s, 7, px, W, H, 60000);
  end(&s);
  int n;
  CHECK(pgs_peek(s.b, s.n, &n) == 1 && n == 1);
  feed(d);
  CHECK(show(d, 0) == 1);
  CHECK(p.fw == 1920 && p.fh == 1080 && p.n == 1);
  CHECK(p.part[0].x == 810 && p.part[0].y == 905 && p.part[0].w == W - 30 &&
        p.part[0].h == H - 9); /* cut to what shows */
  CHECK(p.w == W - 30 && p.h == H - 9);
  int same = 1;
  for (int y = 0; y < p.h; y++)
    for (int x = 0; x < p.w; x++) {
      int c = px[(y + 5) * W + x + 10];
      unsigned want = c == 1 ? 0xffffffff : c == 2 ? 0x000000ff : c == 3 ? 0xff0000ff : 0xffffff80;
      same &= near(at(&p, x, y), want);
    }
  CHECK(same);
  CHECK(show(d, 1) == 0); /* none is forced */
  /* the next set clears it */
  composition(&s, 1920, 1080, NORMAL, 0, 0, 0, NULL);
  end(&s);
  CHECK(pgs_peek(s.b, s.n, &n) == 0 && n == 0);
  feed(d);
  CHECK(show(d, 0) == 0 && p.n == 0 && !p.rgba);
  /* the epoch goes on: the same picture somewhere else, with no data of its own */
  a.x = 100;
  a.y = 50;
  composition(&s, 1920, 1080, NORMAL, 0, 0, 1, &a);
  end(&s);
  feed(d);
  CHECK(show(d, 0) == 1 && p.part[0].x == 110 && p.part[0].y == 55);
  /* a new epoch has nothing of the last one */
  composition(&s, 1920, 1080, EPOCH, 0, 0, 1, &a);
  end(&s);
  feed(d);
  CHECK(show(d, 0) == 0);
  pgs_free(d);
}
static void test_colours(void) { /* a fade: only the palette changes; an SD frame has the other matrix */
  PgsDec *d = pgs_new();
  unsigned char px[64];
  memset(px, 3, sizeof px);
  Place a = { 0, 10, 10, 0, 0, 0, 0, 0 };
  composition(&s, 1920, 1080, BEGIN_HERE, 0, 5, 1, &a);
  colours(&s, 5, 4, PAL);
  object(&s, 0, px, 8, 8, 100);
  end(&s);
  feed(d);
  CHECK(show(d, 0) == 1 && near(at(&p, 0, 0), 0xff0000ff));
  static const unsigned char half[1][5] = { { 3, 63, 240, 102, 90 } };
  composition(&s, 1920, 1080, NORMAL, 1, 5, 1, &a);
  colours(&s, 5, 1, half);
  end(&s);
  feed(d);
  CHECK(show(d, 0) == 1 && near(at(&p, 7, 7), 0xff00005a));
  composition(&s, 1920, 1080, NORMAL, 1, 6, 1, &a); /* another palette, not there */
  feed(d);
  CHECK(show(d, 0) == 0);
  static const unsigned char red601[1][5] = { { 3, 81, 240, 90, 255 } };
  composition(&s, 720, 576, EPOCH, 0, 0, 1, &a);
  colours(&s, 0, 1, red601);
  object(&s, 0, px, 8, 8, 100);
  feed(d);
  CHECK(show(d, 0) == 1 && near(at(&p, 0, 0), 0xff0000ff));
  pgs_free(d);
}
static void test_two(void) { /* two objects, one forced and one in many fragments, one below the other in the picture */
  PgsDec *d = pgs_new();
  static unsigned char big[600 * 100], small[50 * 20];
  for (int i = 0; i < 600 * 100; i++)
    big[i] = (unsigned char)(1 + rnd() % 3); /* (noise: longer than one segment can hold) */
  memset(small, 2, sizeof small);
  Place a[2] = { { 1, 660, 40, 0x40, 0, 0, 0, 0 }, { 2, 900, 960, 0, 0, 0, 0, 0 } };
  composition(&s, 1920, 1080, EPOCH, 0, 0, 2, a);
  colours(&s, 0, 4, PAL);
  object(&s, 1, big, 600, 100, 7001);
  object(&s, 2, small, 50, 20, 7001);
  end(&s);
  long whole = s.n;
  feed(d);
  CHECK(show(d, 0) == 1 && p.n == 2);
  CHECK(p.w == 600 && p.h == 121 && p.part[1].row == 101 && p.part[1].x == 900 && p.part[1].y == 960);
  int same = 1;
  for (int i = 0; i < 600 * 100; i++)
    same &= near(at(&p, i % 600, i / 600), big[i] == 1 ? 0xffffffff : big[i] == 2 ? 0x000000ff : 0xff0000ff);
  CHECK(same);
  CHECK(at(&p, 0, 100) == 0 && at(&p, 0, 101) == 0x000000ff && at(&p, 50, 101) == 0);
  CHECK(show(d, 1) == 1 && p.n == 1 && p.part[0].x == 660 && p.h == 100); /* the forced one alone */
  /* the same split over blocks, a segment each, as some files have it */
  PgsDec *e = pgs_new();
  for (long o = 0; o < whole;) {
    long l = 3 + (s.b[o + 1] << 8 | s.b[o + 2]);
    pgs_feed(e, s.b + o, l);
    o += l;
  }
  CHECK(show(e, 0) == 1 && p.n == 2 && p.w == 600);
  pgs_free(e);
  /* a middle fragment missing: that object ends short, or not at all; the other one still shows */
  composition(&s, 1920, 1080, EPOCH, 0, 0, 2, a);
  colours(&s, 0, 4, PAL);
  long from = s.n;
  object(&s, 1, big, 600, 100, 7001);
  long third = from + 2 * (3 + 4 + 7001) + 7, l = 3 + 4 + 7001;
  memmove(s.b + third, s.b + third + l, (size_t)(s.n - third - l));
  s.n -= l;
  object(&s, 2, small, 50, 20, 7001);
  feed(d);
  CHECK(show(d, 0) == 1 && p.part[p.n - 1].x == 900);
  pgs_free(d);
}
static void test_crop(void) {
  PgsDec *d = pgs_new();
  unsigned char px[100 * 50];
  for (int i = 0; i < 100 * 50; i++)
    px[i] = i % 100 < 40 ? 1 : 3;
  Place a = { 1, 200, 300, 0x80, 30, 10, 20, 15 };
  composition(&s, 1920, 1080, EPOCH, 0, 0, 1, &a);
  colours(&s, 0, 4, PAL);
  object(&s, 1, px, 100, 50, 9000);
  feed(d);
  CHECK(show(d, 0) == 1 && p.w == 20 && p.h == 15 && p.part[0].x == 200 && p.part[0].y == 300);
  CHECK(near(at(&p, 9, 0), 0xffffffff) && near(at(&p, 10, 14), 0xff0000ff));
  static const struct {
    int x, y, cx, cy, cw, ch, w, h;
  } T[] = {
    { 1910, 1070, 0, 0, 100, 50, 10, 10 }, /* past the frame's edge */
    { 0, 0, 90, 40, 500, 500, 10, 10 }, /* past the object's */
    { 0, 0, 100, 0, 5, 5, 0, 0 }, /* outside the object */
    { 0, 0, 0, 0, 0, 0, 0, 0 },
    { 65535, 65535, 65535, 65535, 65535, 65535, 0, 0 },
    { 1920, 0, 0, 0, 50, 50, 0, 0 },
  };
  for (unsigned i = 0; i < sizeof T / sizeof *T; i++) {
    Place b = { 1, T[i].x, T[i].y, 0x80, T[i].cx, T[i].cy, T[i].cw, T[i].ch };
    composition(&s, 1920, 1080, NORMAL, 0, 0, 1, &b);
    feed(d);
    CHECK(show(d, 0) == (T[i].w > 0) && p.w == T[i].w && p.h == T[i].h);
  }
  pgs_free(d);
}
static void test_hostile(void) {
  PgsDec *d = pgs_new();
  /* a picture as large as the format allows is made; larger ones are not */
  static unsigned char line[2] = { 1, 1 };
  Place a = { 1, 0, 0, 0, 0, 0, 0, 0 };
  for (int big = 0; big < 2; big++) {
    int w = big ? 4096 : 1920, h = big ? 2304 : 1080;
    composition(&s, w, h, EPOCH, 0, 0, 1, &a);
    colours(&s, 0, 4, PAL);
    long at0 = seg_open(&s, 0x15);
    p16(&s, 1);
    p8(&s, 0);
    p8(&s, 0xc0);
    p8(&s, 0);
    p16(&s, h * 6 + 4);
    p16(&s, w);
    p16(&s, h);
    for (int y = 0; y < h; y++) { /* one run of the whole line */
      p8(&s, 0);
      p8(&s, 0xc0 | w >> 8);
      p8(&s, w);
      p8(&s, line[0]);
      p16(&s, 0);
    }
    seg_close(&s, at0);
    feed(d);
    CHECK(show(d, 0) == !big);
  }
  /* lines longer than the object, runs of nothing, no end of a line, a run cut at the end of the data */
  static const unsigned char odd[] = { 0, 0xff, 0xff, 1, 0, 0xff, 0xff, 1, 0, 0, 0, 0x80, 1, 0, 0x40, 0, 1, 0, 0xc0 };
  composition(&s, 1920, 1080, EPOCH, 0, 0, 1, &a);
  colours(&s, 0, 4, PAL);
  long at0 = seg_open(&s, 0x15);
  p16(&s, 1);
  p8(&s, 0);
  p8(&s, 0xc0);
  p8(&s, 0);
  p16(&s, sizeof odd + 4);
  p16(&s, 64);
  p16(&s, 64);
  for (unsigned i = 0; i < sizeof odd; i++)
    p8(&s, odd[i]);
  seg_close(&s, at0);
  feed(d);
  CHECK(show(d, 0) == 1 && p.w == 64 && p.h == 2);
  pgs_free(d);

  /* a good epoch with everything in it, then: cut anywhere */
  static unsigned char px[2][120 * 60];
  for (int i = 0; i < 120 * 60; i++) {
    px[0][i] = (unsigned char)(rnd() % 5);
    px[1][i] = (unsigned char)(i / 120 % 5);
  }
  Place two[2] = { { 1, 100, 900, 0x40, 0, 0, 0, 0 }, { 2, 100, 100, 0x80, 5, 5, 60, 40 } };
  composition(&s, 1920, 1080, EPOCH, 0, 0, 2, two);
  window(&s, 0, 0, 1920, 1080);
  colours(&s, 0, 4, PAL);
  object(&s, 1, px[0], 120, 60, 900);
  object(&s, 2, px[1], 120, 60, 65000);
  end(&s);
  composition(&s, 1920, 1080, NORMAL, 1, 0, 2, two);
  colours(&s, 0, 2, PAL);
  end(&s);
  static Seg good;
  good = s;
  s.n = 0;
  for (long cut = 0; cut <= good.n; cut += cut < 200 ? 1 : 37) {
    d = pgs_new();
    unsigned char *b = malloc((size_t)cut + 1); /* (its own size, so that a read past it is seen) */
    b = realloc(b, (size_t)cut ? (size_t)cut : 1);
    memcpy(b, good.b, (size_t)cut);
    int n;
    pgs_peek(b, cut, &n);
    pgs_feed(d, b, cut);
    show(d, 0);
    show(d, 1);
    free(b);
    pgs_free(d);
  }
  /* damaged at random, many sets into one decoder, as a film would */
  d = pgs_new();
  int shown = 0;
  for (int it = 0; it < 20000; it++) {
    long n = good.n;
    unsigned char *b = malloc((size_t)n);
    memcpy(b, good.b, (size_t)n);
    for (int k = (int)(rnd() % 12); k--;)
      b[rnd() % (unsigned)(rnd() & 1 ? n : 120)] = (unsigned char)(rnd() & 1 ? rnd() : rnd() & 1 ? 0xff : 0);
    if (rnd() % 8 == 0)
      for (long k = 0; k < n; k++)
        b[k] = (unsigned char)rnd();
    int o;
    pgs_peek(b, n, &o);
    pgs_feed(d, b, n);
    show(d, 1);
    shown += show(d, 0) == 1;
    CHECK((long)p.w * p.h <= PGS_MAX_PIXELS);
    if (rnd() % 50 == 0)
      pgs_reset(d);
    free(b);
  }
  CHECK(shown > 1000);
  pgs_free(d);
}
static void test_place(void) {
  static const struct {
    float x, y, w, h; /* the film on a 1920x1080 screen */
    int fw, fh;
    float ox, oy, ow, oh;
  } T[] = {
    { 0, 0, 1920, 1080, 1920, 1080, 0, 0, 1920, 1080 }, /* 3840x2160 and 1920x1080 alike */
    { 0, 140, 1920, 800, 1920, 1080, 0, 0, 1920, 1080 }, /* cut to 2.39:1: the lines may stand in the black */
    { 240, 0, 1440, 1080, 1920, 1080, 0, 0, 1920, 1080 }, /* cut to 4:3 */
    { 960, 70, 960, 400, 1920, 1080, 960, 0, 960, 540 }, /* a small picture */
    { 0, 0, 1920, 1080, 1280, 720, 0, 0, 1920, 1080 },
    { 0, 0, 1920, 1080, 720, 576, 0, 0, 1920, 1080 }, /* a DVD's size: as large as the picture */
    { 0, 140, 1920, 800, 720, 480, 0, 0, 1920, 1080 }, /* ...or as that was before its black bars were cut off */
    { 960, 70, 960, 400, 720, 576, 960, 0, 960, 540 },
    { 0, 20, 1920, 1040, 720, 576, 0, 20, 1920, 1040 }, /* (1.85:1 is what a DVD's own frame may hold) */
    { 240, 0, 1440, 1080, 720, 480, 240, 0, 1440, 1080 },
    { 0, 0, 1920, 1080, 0, 0, 0, 0, 1920, 1080 },
  };
  for (unsigned i = 0; i < sizeof T / sizeof *T; i++) {
    float x = T[i].x, y = T[i].y, w = T[i].w, h = T[i].h;
    pgs_place(T[i].fw, T[i].fh, &x, &y, &w, &h);
    CHECK(abs((int)(x - T[i].ox)) < 1 && abs((int)(y - T[i].oy)) < 1 && abs((int)(w - T[i].ow)) < 1 &&
          abs((int)(h - T[i].oh)) < 1);
  }
}
int main(void) {
  test_simple();
  test_colours();
  test_two();
  test_crop();
  test_place();
  test_hostile();
  free(p.rgba);
  if (bad)
    return 1;
  puts("pgs: all passed");
  return 0;
}

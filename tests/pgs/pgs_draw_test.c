/* What is on the screen as the time runs (ui/pgssubs.c, its thread too), over a stub of the reader and of the drawing:
   pictures come and go at their times, a fade recolours one, a jump into the middle of an epoch shows what belongs
   there, a block that is not read yet shows nothing until it is, and the controls lift what stands low. */
#include "core/mkvsubs.h"
#include "core/picsub.h"
#include "ui/gfx.h"
#include "ui/pgssubs.h"
#include "make.h"
#include <pthread.h>
#include <stdio.h>
#include <time.h>

static int bad;
#define CHECK(c)                                    \
  do {                                              \
    if (!(c)) {                                     \
      printf("FAILED line %d: %s\n", __LINE__, #c); \
      bad++;                                        \
    }                                               \
  } while (0)
void plat_thread_background(int level) {
  (void)level;
}
float gfx_layout_w = 1920, gfx_layout_h = 1080;

/* ---- the screen ---- */
static int textures, made, updated, alpha; /* alpha: the top left pixel's of the texture */
static float dx, dy, dw, dh;
static int quads;
GLuint gfx_tex_create(const unsigned char *px, int w, int h, int ch, int linear) {
  (void)linear;
  CHECK(w > 0 && h > 0 && ch == 4);
  alpha = px[3];
  textures++;
  return (GLuint)++made;
}
void gfx_tex_update(GLuint t, const unsigned char *px, int x, int y, int w, int h, int ch) {
  (void)t, (void)x, (void)y, (void)w, (void)h, (void)ch;
  alpha = px[3];
  updated++;
}
void gfx_tex_free(GLuint t) {
  (void)t;
  textures--;
}
void gfx_image(GLuint t, float x, float y, float w, float h, float r, uint32_t c, float u0, float v0, float u1,
               float v1) {
  (void)t, (void)r, (void)c, (void)u0, (void)v0, (void)u1, (void)v1;
  dx = x;
  dy = y;
  dw = w;
  dh = h;
  quads++;
}

/* ---- the reader: a track of 8 blocks ---- */
#define N 8
static const struct {
  double t;
  int state, x, alpha, n; /* n 0: a clear; alpha 0: no palette of its own */
} S[N] = {
  { 1.0, EPOCH, 100, 255, 1 }, /* a picture */
  { 1.5, NORMAL, 100, 200, 1 }, /* fades */
  { 1.54, NORMAL, 100, 120, 1 }, { 1.58, NORMAL, 100, 40, 1 },
  { 1.62, NORMAL, 0, 0, 0 },     { 2.0, NORMAL, 300, 90, 1 }, /* the same picture again, elsewhere */
  { 2.5, EPOCH, 500, 255, 1 },   { 3.0, NORMAL, 0, 0, 0 },
};
static Seg set[N];
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static int here[N];
int mkv_picture_at(MkvSession *s, int n, double t, MkvPictureAt *o) {
  (void)s, (void)n;
  int i = N - 1, ok = 1;
  while (i >= 0 && S[i].t > t)
    i--;
  *o = (MkvPictureAt){ i, i, i < 0 ? -1 : S[i].t, i + 1 < N ? S[i + 1].t : 1e12, 1e12 };
  pthread_mutex_lock(&mu);
  for (int j = i; j >= 0; j--) { /* (as mkvsubs has it: a clear stands alone, what goes on needs its epoch) */
    ok &= here[j];
    o->from = j;
    if (S[j].state == EPOCH || (j == i && !S[j].n))
      break;
  }
  pthread_mutex_unlock(&mu);
  return ok;
}
int mkv_picture_kind(MkvSession *s, int n, unsigned char **priv, long *len) {
  (void)s, (void)n;
  *priv = NULL;
  *len = 0;
  return PICSUB_PGS;
}
unsigned char *mkv_picture_block(MkvSession *s, int n, int i, long *len) {
  (void)s, (void)n;
  unsigned char *b = malloc((size_t)set[i].n);
  memcpy(b, set[i].b, (size_t)set[i].n);
  *len = set[i].n;
  return b;
}
static void sets(void) {
  unsigned char px[40 * 20];
  memset(px, 1, sizeof px);
  for (int i = 0; i < N; i++) {
    here[i] = 1;
    Place a = { 1, S[i].x, 1000, 0, 0, 0, 0, 0 };
    composition(&set[i], 1920, 1080, S[i].state, 0, 0, S[i].n, &a);
    unsigned char e[1][5] = { { 1, 235, 128, 128, (unsigned char)S[i].alpha } };
    if (S[i].alpha)
      colours(&set[i], 0, 1, (const unsigned char (*)[5])e);
    if (S[i].state == EPOCH)
      object(&set[i], 1, px, 40, 20, 60000);
    end(&set[i]);
  }
}
static double wall(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec / 1e9;
}
static void nap(int ms) {
  struct timespec t = { 0, ms * 1000000L };
  nanosleep(&t, NULL);
}
static int drawn(float bottom, float moved) { /* the block whose picture is on the screen, -1 none */
  quads = 0;
  if (!pgssubs_draw(0, 0, 1920, 1080, 0, bottom, moved))
    return -1;
  for (int i = 0; i < N; i++)
    if (S[i].n && S[i].x == (int)dx && S[i].alpha == alpha)
      return i;
  return -2;
}
static int due(double t) {
  int i = N - 1;
  while (i >= 0 && S[i].t > t)
    i--;
  return i >= 0 && S[i].n ? i : -1;
}
static MkvSession *const film = (MkvSession *)&bad; /* (never looked into) */
static void test_runs(void) {
  double t0 = wall() - .5, t;
  int frames = 0, late = 0, wrong = 0;
  pgssubs_open(film, 0);
  while ((t = wall() - t0) < 3.3) {
    pgssubs_tick(t, 1);
    int d = drawn(86, 0);
    frames++;
    if (d != due(t)) {
      late++;
      wrong += d != due(t - 0.1) && d != -1; /* (a busy machine may be late with one; never early, never another) */
    }
    nap(8);
  }
  printf("%d frames, %d of them late; %d textures made, %d updated\n", frames, late, made, updated);
  CHECK(wrong == 0 && late < frames / 8);
  CHECK(textures == 1 && updated >= 2); /* one at a time, and a fade makes none */
}
static int shown_at(double t) {
  for (int i = 0; i < 40; i++) {
    pgssubs_tick(t, 0);
    nap(5);
  }
  return drawn(86, 0);
}
static void test_jumps(void) {
  static const double T[] = { 1.2, 1.55, 0.5, 1.7, 2.2, 1.59, 2.7, 3.5, 1.51, 2.1 };
  for (unsigned i = 0; i < sizeof T / sizeof *T; i++) /* (paused) */
    CHECK(shown_at(T[i]) == due(T[i]));
  /* from the clear on, played: the next set goes on with an epoch the decoder has not seen from its start */
  pgssubs_close();
  pgssubs_open(film, 0);
  CHECK(shown_at(1.7) == -1);
  double t0 = wall() - 1.7, t;
  while ((t = wall() - t0) < 2.2) {
    pgssubs_tick(t, 1);
    nap(8);
  }
  CHECK(drawn(86, 0) == 5);
  /* not read yet: nothing, not the picture before it; then it comes */
  pthread_mutex_lock(&mu);
  here[6] = 0;
  pthread_mutex_unlock(&mu);
  CHECK(shown_at(2.1) == 5 && shown_at(2.7) == -1);
  pthread_mutex_lock(&mu);
  here[6] = 1;
  pthread_mutex_unlock(&mu);
  CHECK(shown_at(2.7) == 6);
  /* it is read just before its time, while the last one shows */
  pthread_mutex_lock(&mu);
  here[6] = 0;
  pthread_mutex_unlock(&mu);
  shown_at(2.1);
  t0 = wall() - 2.1;
  while ((t = wall() - t0) < 2.9) {
    if (t > 2.42) {
      pthread_mutex_lock(&mu);
      here[6] = 1;
      pthread_mutex_unlock(&mu);
    }
    pgssubs_tick(t, 1);
    if (t < 2.49)
      CHECK(drawn(86, 0) == 5);
    nap(8);
  }
  CHECK(drawn(86, 0) == 6);
}
static void test_place(void) {
  CHECK(shown_at(1.2) == 0 && dx == 100 && dy == 1000 && dw == 40 && dh == 20 && quads == 1);
  drawn(420, 334); /* the controls are up */
  CHECK(dy + dh == 1080 - 420);
  drawn(116, 30); /* on their way */
  CHECK(dy < 1000 && dy > 960);
  pgssubs_draw(0, 0, 1920, 1080, 108, 194, 0); /* the viewer's position */
  CHECK(dy == 892);
  pgssubs_draw(0, 0, 1920, 1080, -200, 86, 0); /* never off the screen */
  CHECK(dy + dh < 1080);
  pgssubs_draw(960, 0, 960, 540, 0, 86, 0);
  CHECK(dx == 1010 && dy == 500 && dw == 20 && dh == 10);
}
int main(void) {
  sets();
  test_runs();
  test_jumps();
  test_place();
  pgssubs_close();
  CHECK(textures == 0 && !pgssubs_draw(0, 0, 1920, 1080, 0, 86, 0));
  nap(400); /* (the threads end) */
  if (bad)
    return 1;
  puts("pgs on the screen: all passed");
  return 0;
}

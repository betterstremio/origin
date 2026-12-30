#include "ui/pgssubs.h"
#include "core/picsub.h"
#include "platform/plat.h"
#include "ui/gfx.h"
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define LEAD_S 0.2 /* a picture is made this long before its time */
#define EDGE 0.02f /* of the screen: nothing nearer to its edge once moved */

typedef struct {
  double s, e; /* shows from s until e */
  PgsPicture p; /* n 0: nothing shows then */
} Shot;
typedef struct {
  pthread_mutex_t mu;
  pthread_cond_t cv;
  int refs, dead; /* the thread's and the main thread's; dead: the reader may be gone */
  MkvSession *mkv;
  int track;
  double t, tAt; /* the time the main thread said last, and when */
  int playing;
  unsigned gen; /* a jump: what was made ahead is for another place */
  Shot *next; /* made, not taken yet */
} Inst;
static Inst *cur; /* the open one */
static struct {
  Shot s;
  GLuint tex;
  int tw, th;
} shown; /* on the screen, or until its time is over (its pixels are in the texture) */

static double wall(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec / 1e9;
}
static void shot_free(Shot *f) {
  if (f)
    free(f->p.rgba);
  free(f);
}
static void unref(Inst *A) { /* (under mu, which it lets go) */
  int last = !--A->refs;
  pthread_mutex_unlock(&A->mu);
  if (!last)
    return;
  shot_free(A->next);
  pthread_mutex_destroy(&A->mu);
  pthread_cond_destroy(&A->cv);
  free(A);
}
static void wait_a_bit(Inst *A, double secs) { /* under mu */
  struct timespec ts;
  clock_gettime(CLOCK_REALTIME, &ts);
  long long ns = ts.tv_nsec + (long long)(secs * 1e9);
  ts.tv_sec += ns / 1000000000;
  ts.tv_nsec = ns % 1000000000;
  pthread_cond_timedwait(&A->cv, &A->mu, &ts);
}
/* the thread holds mu but for the decoding, so the reader it asks is there: pgssubs_close sets dead under mu */
static void *run(void *arg) {
  Inst *A = arg;
  plat_thread_background(5);
  PicDec *d = NULL;
  int base = 0, fed = -2; /* the decoder has the blocks base..fed; -2 none */
  int made = -2, whole = 0; /* the block the last picture was made for, -2 none, and that it was all read by then */
  double madeAt = 0; /* its time, which may still be to come */
  unsigned gen = 0;
  pthread_mutex_lock(&A->mu);
  if (!A->dead) {
    unsigned char *priv;
    long n;
    int kind = mkv_picture_kind(A->mkv, A->track, &priv, &n);
    d = kind ? picdec_new(kind, priv, n) : NULL;
    free(priv);
  }
  while (d && !A->dead) {
    if (gen != A->gen) {
      gen = A->gen;
      made = -2;
    }
    double now = A->t + (A->playing ? wall() - A->tAt : 0);
    MkvPictureAt at;
    int r = mkv_picture_at(A->mkv, A->track, made != -2 && madeAt > now ? madeAt : now, &at);
    if (r >= 0 && made == at.i && whole && at.e - now < LEAD_S) /* this one is done: the next */
      r = mkv_picture_at(A->mkv, A->track, at.e, &at);
    if (r < 0 || (made == at.i && (whole || !r))) {
      double w = r > 0 ? at.e - LEAD_S - now : 0.1;
      wait_a_bit(A, w < 0.01 ? 0.01 : w > 0.25 ? 0.25 : w);
      continue;
    }
    if (A->next && made != at.i && A->next->e > now) { /* the last one is not taken yet, and its time not over */
      wait_a_bit(A, 0.02);
      continue;
    }
    Shot *f = calloc(1, sizeof *f);
    if (!f) {
      wait_a_bit(A, 0.25);
      continue;
    }
    f->s = at.s;
    f->e = fmin(at.e, at.shows);
    if (r > 0 && at.i >= 0) {
      if (fed == -2 || base > at.from || fed < at.from - 1 || fed > at.i) {
        picdec_reset(d);
        base = at.from;
        fed = base - 1;
      }
      while (fed < at.i && !A->dead) {
        long n = 0;
        unsigned char *b = mkv_picture_block(A->mkv, A->track, ++fed, &n);
        pthread_mutex_unlock(&A->mu);
        if (b)
          picdec_feed(d, b, n);
        free(b);
        pthread_mutex_lock(&A->mu);
      }
      pthread_mutex_unlock(&A->mu);
      picdec_picture(d, &f->p);
      pthread_mutex_lock(&A->mu);
    }
    if (gen != A->gen) { /* a jump meanwhile */
      shot_free(f);
      continue;
    }
    made = at.i;
    madeAt = at.s;
    whole = r > 0;
    shot_free(A->next);
    A->next = f;
  }
  unref(A);
  picdec_free(d);
  return NULL;
}

/* ---- the main thread ---- */
void pgssubs_open(MkvSession *mkv, int n) {
  if (cur && cur->mkv == mkv && cur->track == n)
    return;
  pgssubs_close();
  Inst *A = calloc(1, sizeof *A);
  if (!A)
    return;
  A->mkv = mkv;
  A->track = n;
  A->refs = 2;
  A->t = -1;
  A->tAt = wall();
  pthread_mutex_init(&A->mu, NULL);
  pthread_cond_init(&A->cv, NULL);
  cur = A;
  pthread_t th;
  if (pthread_create(&th, NULL, run, A)) {
    A->refs = 1; /* (no memory for one: nothing shows; not tried again every frame) */
    return;
  }
  pthread_detach(th);
}
void pgssubs_close(void) {
  if (shown.tex)
    gfx_tex_free(shown.tex);
  memset(&shown, 0, sizeof shown);
  if (!cur)
    return;
  Inst *A = cur;
  cur = NULL;
  pthread_mutex_lock(&A->mu);
  A->dead = 1;
  pthread_cond_signal(&A->cv);
  unref(A);
}
void pgssubs_tick(double t, int playing) {
  Inst *A = cur;
  if (!A)
    return;
  Shot *f = NULL;
  pthread_mutex_lock(&A->mu);
  double pred = A->t + (A->playing ? wall() - A->tAt : 0);
  int jump = fabs(pred - t) > 0.3;
  if (jump) { /* a seek, or another delay */
    A->gen++;
    shot_free(A->next);
    A->next = NULL;
  }
  if (jump || playing != A->playing)
    pthread_cond_signal(&A->cv);
  A->t = t;
  A->tAt = wall();
  A->playing = playing;
  if (A->next && t >= A->next->s) {
    f = A->next;
    A->next = NULL;
    pthread_cond_signal(&A->cv);
  }
  pthread_mutex_unlock(&A->mu);
  if (!f)
    return;
  PgsPicture *p = &f->p;
  if (p->n) {
    if (shown.tex && shown.tw == p->w && shown.th == p->h)
      gfx_tex_update(shown.tex, p->rgba, 0, 0, p->w, p->h, 4); /* (a fade: the same picture in other colours) */
    else {
      if (shown.tex)
        gfx_tex_free(shown.tex);
      shown.tex = gfx_tex_create(p->rgba, p->w, p->h, 4, 1);
      shown.tw = p->w;
      shown.th = p->h;
    }
  }
  shown.s = *f;
  shown.s.p.rgba = NULL;
  shot_free(f);
}
int pgssubs_draw(float x, float y, float w, float h, float raise, float bottom, float moved) {
  const PgsPicture *p = &shown.s.p;
  if (!cur || !shown.tex || !p->n || cur->t < shown.s.s || cur->t >= shown.s.e)
    return 0;
  pgs_place(p->fw, p->fh, &x, &y, &w, &h);
  float kx = w / p->fw, ky = h / p->fh;
  for (int i = 0; i < p->n; i++) {
    const PgsPart *q = &p->part[i];
    float pw = q->w * kx, ph = q->h * ky, px = x + q->x * kx, py = y + q->y * ky;
    if (q->y + q->h / 2 > p->fh / 2) {
      py -= raise;
      float over = py + ph - (SB_H - bottom);
      if (moved > 0 && over > 0)
        py -= over * fminf(1, moved / 60); /* (no jump as the lines begin to glide) */
    }
    py = fmaxf(SB_H * EDGE, fminf(py, SB_H * (1 - EDGE) - ph));
    float v = (float)q->row / shown.th;
    gfx_image(shown.tex, px, py, pw, ph, 0, WHITE_A(255), 0, v, (float)q->w / shown.tw, v + (float)q->h / shown.th);
  }
  return 1;
}

/* A made-up Samsung media player, under the real src/platform/tizen/video_tizen.c and alternate_audio.c.
   It keeps the rules of Samsung's own header (capi-media-player player.h, Tizen 3.0 rootstrap):
   - player_start: only from READY or PAUSED, else PLAYER_ERROR_INVALID_STATE (..22)
   - player_pause: only from PLAYING
   - player_set_play_position: from READY/PLAYING/PAUSED; "Normally application need to wait for
     player_seek_completed_cb() before calling it again. Otherwise it will return PLAYER_ERROR_SEEK_FAILED" (..21)
   Knobs: FK.*  Times in ms of real time. */
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#define E_SEEK ((int)0xfe6c0021)
#define E_STATE ((int)0xfe6c0022)
static struct {
  int prepMs, seekMs, callMs, noSeekCb, lenMs, nCreate, nStart, nSeekOk, nSeekRefused, nBadStart, quiet, noJumps;
  char uris[16][300];
} FK = { .prepMs = 300, .seekMs = 700, .lenMs = 7200000 };
typedef struct FkP {
  int state, id, dead;
  double base, from;
  int seekTo, track;
  double seekAt;
  void (*seekCb)(void *);
  void *seekU;
  void (*prepCb)(void *);
  void *prepU;
  double prepAt;
  void (*endCb)(void *);
  void *endU;
  void (*errCb)(int, void *);
  void *errU;
  void (*bufCb)(int, void *);
  void *bufU;
  int frozen;
} FkP;
static pthread_mutex_t fkMu = PTHREAD_MUTEX_INITIALIZER;
static FkP *fkNow;
static double fk_t(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}
static double fk_pos(FkP *p) {
  double x = p->base + (p->state == 3 && !p->frozen ? fk_t() - p->from : 0);
  return x > FK.lenMs ? FK.lenMs : x;
}
static void fk_set(FkP *p, double ms) {
  p->base = ms;
  p->from = fk_t();
}
static void *fk_run(void *a) {
  FkP *p = a;
  for (;;) {
    usleep(5000);
    pthread_mutex_lock(&fkMu);
    if (p->dead) {
      pthread_mutex_unlock(&fkMu);
      return NULL;
    }
    void (*cb)(void *) = NULL;
    void *u = NULL;
    if (p->prepAt && fk_t() >= p->prepAt) {
      p->prepAt = 0;
      p->state = 2;
      cb = p->prepCb;
      u = p->prepU;
    } else if (p->seekAt && fk_t() >= p->seekAt) {
      p->seekAt = 0;
      fk_set(p, p->seekTo);
      if (!FK.noSeekCb) {
        cb = p->seekCb;
        u = p->seekU;
      }
    } else if (p->state == 3 && fk_pos(p) >= FK.lenMs && p->endCb) {
      cb = p->endCb;
      u = p->endU;
      p->endCb = NULL;
    }
    pthread_mutex_unlock(&fkMu);
    if (cb)
      cb(u);
  }
}
static void fk_slow(void) {
  if (FK.callMs)
    usleep(FK.callMs * 1000);
}
static int fk_create(void **h) {
  FkP *p = calloc(1, sizeof *p);
  p->state = 1;
  p->id = ++FK.nCreate;
  *h = fkNow = p;
  pthread_t t;
  pthread_create(&t, NULL, fk_run, p);
  pthread_detach(t);
  return 0;
}
static int fk_destroy(void *h) {
  pthread_mutex_lock(&fkMu);
  ((FkP *)h)->dead = 1;
  pthread_mutex_unlock(&fkMu);
  return 0;
}
static int fk_uri(void *h, const char *u) {
  snprintf(FK.uris[((FkP *)h)->id & 15], 300, "%s", u);
  return 0;
}
static int fk_disp(void *h, int a, void *w, int x, int y, int z, int q) {
  return 0;
}
static int fk_i(void *h, int a) {
  return 0;
}
static int fk_roi(void *h, int a, int b, int c, int d) {
  return 0;
}
static int fk_prep(void *h, void (*cb)(void *), void *u) {
  FkP *p = h;
  pthread_mutex_lock(&fkMu);
  p->prepCb = cb;
  p->prepU = u;
  p->prepAt = fk_t() + FK.prepMs;
  pthread_mutex_unlock(&fkMu);
  return 0;
}
static int fk_unprep(void *h) {
  ((FkP *)h)->state = 1;
  return 0;
}
static int fk_start(void *h) {
  FkP *p = h;
  fk_slow();
  pthread_mutex_lock(&fkMu);
  int r = 0;
  if (p->state != 2 && p->state != 4) {
    r = E_STATE;
    FK.nBadStart++;
  } else {
    FK.nStart++;
    double b = fk_pos(p);
    p->state = 3;
    fk_set(p, b);
  }
  pthread_mutex_unlock(&fkMu);
  return r;
}
static int fk_stop(void *h) {
  ((FkP *)h)->state = 2;
  return 0;
}
static int fk_pause(void *h) {
  FkP *p = h;
  pthread_mutex_lock(&fkMu);
  int r = 0;
  if (p->state != 3)
    r = E_STATE;
  else {
    double b = fk_pos(p);
    p->state = 4;
    fk_set(p, b);
  }
  pthread_mutex_unlock(&fkMu);
  return r;
}
static int fk_seek(void *h, int ms, bool acc, void (*cb)(void *), void *u) {
  FkP *p = h;
  fk_slow();
  pthread_mutex_lock(&fkMu);
  int r = 0;
  if (p->state < 2)
    r = E_STATE;
  else if (p->seekAt || FK.noJumps) {
    r = E_SEEK;
    FK.nSeekRefused++;
  } else {
    FK.nSeekOk++;
    p->seekTo = ms;
    p->seekCb = cb;
    p->seekU = u;
    p->seekAt = fk_t() + FK.seekMs;
  }
  pthread_mutex_unlock(&fkMu);
  if (!FK.quiet)
    fprintf(FK.quiet ? stderr : stdout, "      (TV: jump to %d s %s)\n", ms / 1000,
            r ? "REFUSED, the one before is not done" : "taken");
  return r;
}
static int fk_getpos(void *h, int *ms) {
  pthread_mutex_lock(&fkMu);
  *ms = (int)fk_pos(h);
  pthread_mutex_unlock(&fkMu);
  return 0;
}
static int fk_dur(void *h, int *ms) {
  *ms = FK.lenMs;
  return 0;
}
static int fk_state(void *h, int *s) {
  *s = ((FkP *)h)->state;
  return 0;
}
static int fk_cend(void *h, void (*cb)(void *), void *u) {
  ((FkP *)h)->endCb = cb;
  ((FkP *)h)->endU = u;
  return 0;
}
static int fk_cerr(void *h, void (*cb)(int, void *), void *u) {
  ((FkP *)h)->errCb = cb;
  ((FkP *)h)->errU = u;
  return 0;
}
static int fk_cbuf(void *h, void (*cb)(int, void *), void *u) {
  ((FkP *)h)->bufCb = cb;
  ((FkP *)h)->bufU = u;
  return 0;
}
static int fk_ntr(void *h, int t, int *n) {
  *n = t == 1 ? 3 : t == 2;
  return 0;
}
static int fk_lang(void *h, int t, int i, char **c) {
  static const char *L[] = { "en", "es", "fr" };
  *c = strdup(L[i % 3]);
  return 0;
}
static int fk_cur(void *h, int t, int *i) {
  *i = ((FkP *)h)->track;
  return 0;
}
static int fk_sel(void *h, int t, int i) {
  if (t == 1)
    ((FkP *)h)->track = i;
  return 0;
}
static int fk_ao(void *h, bool b) {
  return 0;
}
static int fk_vol(void *h, float a, float b) {
  return 0;
}
static int fk_size(void *h, int *w, int *q) {
  *w = 1920;
  *q = 1080;
  return 0;
}
static int fk_prog(void *h, int *a, int *b) {
  *a = 0;
  int c = (int)((fk_pos(h) + 60000) * 100 / FK.lenMs);
  *b = c > 100 ? 100 : c;
  return 0;
}
static int fk_codec(void *h, char **a, char **v) {
  *a = strdup("aac");
  *v = strdup("h264");
  return 0;
}
static int fk_vroi(void *h, double a, double b, double c, double d) {
  return 0;
}
static void fk_fill(void) {
  P.create = fk_create;
  P.destroy = fk_destroy;
  P.set_uri = fk_uri;
  P.set_ecore_wl_display = fk_disp;
  P.set_display_mode = fk_i;
  P.set_display_roi_area = fk_roi;
  P.prepare_async = fk_prep;
  P.unprepare = fk_unprep;
  P.start = fk_start;
  P.stop = fk_stop;
  P.pause = fk_pause;
  P.set_play_position = fk_seek;
  P.get_play_position = fk_getpos;
  P.get_duration = fk_dur;
  P.get_state = fk_state;
  P.set_completed_cb = fk_cend;
  P.set_error_cb = fk_cerr;
  P.set_buffering_cb = fk_cbuf;
  P.get_track_count = fk_ntr;
  P.get_track_language_code = fk_lang;
  P.get_current_track = fk_cur;
  P.select_track = fk_sel;
  P.set_audio_only = fk_ao;
  P.set_volume = fk_vol;
  P.get_video_size = fk_size;
  P.get_streaming_download_progress = fk_prog;
  P.get_codec_info = fk_codec;
  P.set_subtitle_silent = fk_i;
  P.set_video_roi = fk_vroi;
  lib = (void *)1;
  alt_setup();
}
/* what the TV says by itself */
static void fk_error(int c) {
  FkP *p = fkNow;
  p->frozen = 1;
  p->errCb(c, p->errU);
}
static void fk_buffer(int pct) {
  FkP *p = fkNow;
  pthread_mutex_lock(&fkMu);
  double b = fk_pos(p);
  p->frozen = pct < 100;
  fk_set(p, b);
  pthread_mutex_unlock(&fkMu);
  p->bufCb(pct, p->bufU);
}

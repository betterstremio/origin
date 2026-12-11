/* tests/tizen-alt: the alternate-audio state machine of the Tizen player against a mocked native player and a fake clock.
   Covers the races of a seek and of a stop: activation and the hand-over of the sound, a pause while the second player seeks,
   a resync after the picture's own seek, a stop during activation, a failure, a short alternate stream, and a source that
   keeps landing off the picture (the drift resync must back off). */
#include "alternate_audio.h"
#include "alternate_audio_worker.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { IDLE = 1, READY = 2, PLAYING = 3, PAUSED = 4 };
typedef struct Mock {
  int state, pos, tracks, audioOnly, destroyed, seekPending, seekTarget;
  float vol;
  void (*prepared)(void *), (*ended)(void *), (*seekCb)(void *);
  void (*error)(int, void *);
  void *tPrepared, *tEnded, *tSeek, *tError;
} Mock;

static double g_now = 100;
static Mock primary = { .state = PLAYING, .vol = 1 };
static Mock *alt;           /* the alternate player, while one exists */
static int created, destroyed, seeks, lastSeek, resolves, resolveGen, wakes;
static int fails;

#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static int m_create(void **h) { Mock *m = calloc(1, sizeof *m); m->state = IDLE; m->tracks = 1; m->vol = 1; alt = m; created++; *h = m; return 0; }
static int m_destroy(void *h) { Mock *m = h; m->destroyed = 1; destroyed++; if (alt == m) alt = NULL; free(m); return 0; }
static int m_set_uri(void *h, const char *u) { return 0; }
static int m_set_error_cb(void *h, void (*cb)(int, void *), void *t) { Mock *m = h; m->error = cb; m->tError = t; return 0; }
static int m_set_completed_cb(void *h, void (*cb)(void *), void *t) { Mock *m = h; m->ended = cb; m->tEnded = t; return 0; }
static int m_prepare(void *h, void (*cb)(void *), void *t) { Mock *m = h; m->prepared = cb; m->tPrepared = t; return 0; }
static int m_unprepare(void *h) { ((Mock *)h)->state = IDLE; return 0; }
static int m_start(void *h) { ((Mock *)h)->state = PLAYING; return 0; }
static int m_stop(void *h) { ((Mock *)h)->state = READY; return 0; }
static int m_pause(void *h) { ((Mock *)h)->state = PAUSED; return 0; }
static int m_seek(void *h, int ms, bool acc, void (*cb)(void *), void *t) {
  Mock *m = h; m->seekPending = 1; m->seekTarget = ms; m->seekCb = cb; m->tSeek = t; seeks++; lastSeek = ms; return 0; }
static int m_get_pos(void *h, int *ms) { *ms = ((Mock *)h)->pos; return 0; }
static int m_get_state(void *h, int *s) { *s = ((Mock *)h)->state; return 0; }
static int m_tracks(void *h, int type, int *n) { *n = ((Mock *)h)->tracks; return 0; }
static int m_volume(void *h, float l, float r) { ((Mock *)h)->vol = l; return 0; }
static int m_audio_only(void *h, bool on) { ((Mock *)h)->audioOnly = on; return 0; }

static double h_now(void) { return g_now; }
static void h_wake(void) { wakes++; }
static int h_resolve(const char *url, int gen) { resolves++; resolveGen = gen; return 1; } /* (answered later, as another thread does) */

static void reset(void) {
  AltPlayerOps o = { m_create, m_destroy, m_set_uri, m_set_error_cb, m_set_completed_cb, m_prepare, m_unprepare, m_start, m_stop,
                     m_pause, m_seek, m_get_pos, m_get_state, m_tracks, m_volume, m_audio_only };
  AltHost h = { h_now, h_wake, h_resolve };
  alt_init(&o, &h);
  tizen_audio_source_stop();
  tizen_audio_source_failed();
  tizen_audio_source_sync(0);
  primary.vol = 1; primary.state = PLAYING;
  /* the worker takes the stop in on its next pass; this pass leaves it with nothing open */
  alt_update(&primary, 1, PLAYING, 1000, 1);
  g_now += 1; created = destroyed = seeks = resolves = 0;
}
static int pos_of(int ms) { return ms; }
static void tick(int ms, int state, int playing) { g_now += 0.25; alt_update(&primary, 1, state, pos_of(ms), playing); }
/* finish the alternate's pending seek the way the TV does: it lands `lag` ms before the target */
static void land(int lag) {
  if (!alt || !alt->seekPending) return;
  alt->seekPending = 0; alt->pos = alt->seekTarget - lag; alt->seekCb(alt->tSeek);
}
/* request, resolve, open and prepare the alternate; leaves it waiting for its first seek */
static void open_alt(int pos) {
  CHECK(alt_request("http://a/b", 80));
  CHECK(tizen_audio_source_status() == 1);
  CHECK(resolves == 1);
  tick(pos, PLAYING, 1);
  CHECK(created == 0); /* (still resolving: the worker waits) */
  alt_source_resolved(resolveGen, "http://final/b");
  tick(pos, PLAYING, 1);
  CHECK(created == 1 && alt);
  alt->state = READY; alt->prepared(alt->tPrepared);
}
/* all the way to the sound handed over */
static void activate(int pos) {
  open_alt(pos);
  tick(pos, PLAYING, 1);            /* ready: audio only, silent, and a resync asked */
  CHECK(alt->audioOnly && alt->vol == 0);
  CHECK(seeks == 1 && lastSeek == pos);
  land(0);
  tick(pos, PLAYING, 1);            /* seek done: it starts, the picture's own sound goes out */
  CHECK(alt->state == PLAYING && primary.vol == 0 && alt->vol > 0.79f && alt->vol < 0.81f);
  CHECK(tizen_audio_source_status() == 2);
}

static void t_activate_and_stop(void) {
  puts("activation, hand-over of the sound, stop");
  reset(); activate(5000);
  tizen_audio_source_stop();
  tick(6000, PLAYING, 1);
  CHECK(!alt && destroyed == 1 && primary.vol > 0.79f && primary.vol < 0.81f && tizen_audio_source_status() == 0); /* (the picture's sound back at the app's volume) */
}
static void t_pause_during_seek(void) {
  puts("pause while the alternate seeks does not time it out");
  reset(); activate(5000);
  tizen_audio_source_sync(0);
  tick(5250, PLAYING, 1);
  CHECK(seeks == 2 && alt->seekPending);
  for (int i = 0; i < 80; i++) { /* 20 s of a paused picture, well past the 8 s limit */
    tick(5250, PAUSED, 0);
  }
  CHECK(tizen_audio_source_status() == 2 && alt);
  tick(5250, PLAYING, 1);
  land(0);
  tick(5300, PLAYING, 1);
  CHECK(alt && alt->vol > 0.79f && tizen_audio_source_status() == 2); /* the sound comes back after the seek */
}
static void t_primary_seek(void) {
  puts("a seek of the picture: the alternate waits for the picture to land, then resyncs");
  reset(); activate(5000);
  alt_primary_seek_begin();
  alt_primary_seek_issued();
  CHECK(alt->vol == 0); /* (silent while the picture is somewhere else) */
  int before = seeks;
  tick(5250, PLAYING, 1); /* the picture still reports its old position */
  CHECK(seeks == before);
  alt_primary_seek_done();
  tick(60000, PLAYING, 1);
  CHECK(seeks == before + 1 && lastSeek == 60000);
  land(0);
  tick(60000, PLAYING, 1);
  CHECK(alt->vol > 0.79f && tizen_audio_source_status() == 2);
}
static void t_primary_seek_never_lands(void) {
  puts("a picture seek whose callback never comes does not hold the alternate for ever");
  reset(); activate(5000);
  alt_primary_seek_begin();
  alt_primary_seek_issued();
  g_now += 11; /* past the 10 s wait */
  int before = seeks;
  tick(60000, PLAYING, 1);
  CHECK(seeks == before + 1);
}
static void t_stop_during_activation(void) {
  puts("a stop during activation: the old request never marks itself active");
  reset(); open_alt(5000);
  Mock *old = alt; void (*prep)(void *) = old->prepared; void *tok = old->tPrepared;
  tizen_audio_source_stop();
  prep(tok);                                    /* the old player's late word */
  old->error(7, old->tError);
  tick(5000, PLAYING, 1);
  CHECK(!alt && tizen_audio_source_status() == 0 && !tizen_audio_source_failed());
  /* a new request right after: the old answers are still ignored and the new one works */
  reset(); open_alt(5000);
  tizen_audio_source_stop();
  CHECK(alt_request("http://c/d", 50));
  alt_source_resolved(resolveGen, "http://final/d");
  tick(5000, PLAYING, 1);
  CHECK(created == 2 && tizen_audio_source_status() == 1);
}
static void t_stale_resolve(void) {
  puts("an address resolved for a replaced request is dropped");
  reset();
  CHECK(alt_request("http://a/b", 80));
  int first = resolveGen;
  CHECK(alt_request("http://c/d", 80));
  alt_source_resolved(first, "http://stale");
  tick(5000, PLAYING, 1);
  CHECK(created == 0); /* (the second is still being resolved) */
  alt_source_resolved(resolveGen, "http://fresh");
  tick(5000, PLAYING, 1);
  CHECK(created == 1);
}
static void t_failure(void) {
  puts("an error falls back to the original audio");
  reset(); activate(5000);
  alt->error(3, alt->tError);
  tick(5250, PLAYING, 1);
  CHECK(!alt && primary.vol > 0.79f && primary.vol < 0.81f);
  CHECK(tizen_audio_source_failed() == 1 && tizen_audio_source_status() == 0);
}
static void t_not_ready(void) {
  puts("an alternate that never prepares gives up after 15 s");
  reset(); open_alt(5000);
  alt->prepared = NULL;
  alt->state = IDLE;
  /* (never answer: the prepared flag was consumed by open_alt, so make a fresh one that is not answered) */
  tizen_audio_source_stop(); tick(5000, PLAYING, 1);
  CHECK(alt_request("http://a/b", 80)); alt_source_resolved(resolveGen, "http://x");
  tick(5000, PLAYING, 1);
  CHECK(alt);
  for (int i = 0; i < 70; i++) tick(5000, PLAYING, 1);
  CHECK(!alt && tizen_audio_source_failed() == 1);
}
static void t_short_alternate(void) {
  puts("an alternate that ends before the picture hands the sound back with no failure");
  reset(); activate(5000);
  alt->ended(alt->tEnded);
  tick(5250, PLAYING, 1);
  CHECK(!alt && primary.vol > 0.79f && tizen_audio_source_status() == 0 && !tizen_audio_source_failed());
}
static void t_primary_pause(void) {
  puts("the picture paused: the alternate pauses and resyncs when it resumes");
  reset(); activate(5000);
  alt_primary_paused();
  CHECK(alt->state == PAUSED);
  int before = seeks;
  tick(5000, PLAYING, 1);
  CHECK(seeks == before + 1);
}
static void t_drift_backs_off(void) {
  puts("a source that lands 1.5 s off the picture is not sought every 3 s");
  reset(); activate(5000);
  int pos = 5000, base = seeks;
  alt->pos -= 1500;
  for (int i = 0; i < 480; i++) { /* two minutes */
    pos += 250; alt->pos += 250;
    tick(pos, PLAYING, 1);
    if (alt->seekPending) land(1500);
    CHECK(alt);
  }
  int n = seeks - base;
  printf("   %d drift resyncs in two minutes\n", n);
  CHECK(n >= 3 && n <= 8);
  /* the user's own resync still goes at once */
  int s = seeks;
  tizen_audio_source_sync(250);
  tick(pos, PLAYING, 1);
  CHECK(seeks == s + 1);
  /* and once the alternate is back in step the next drift is looked at after 3 s again */
  land(0);
  for (int i = 0; i < 8; i++) { pos += 250; alt->pos = pos - 250; tick(pos, PLAYING, 1); }
  s = seeks;
  alt->pos = pos - 2000;
  g_now += 3.5;
  tick(pos, PLAYING, 1);
  CHECK(seeks == s + 1);
}
static void t_unavailable(void) {
  puts("without the audio-only calls the feature is off");
  AltPlayerOps o = { 0 };
  AltHost h = { h_now, h_wake, h_resolve };
  alt_init(&o, &h);
  CHECK(!tizen_audio_source_available());
}

int main(void) {
  t_unavailable();
  t_activate_and_stop();
  t_pause_during_seek();
  t_primary_seek();
  t_primary_seek_never_lands();
  t_stop_during_activation();
  t_stale_resolve();
  t_failure();
  t_not_ready();
  t_short_alternate();
  t_primary_pause();
  t_drift_backs_off();
  printf(fails ? "%d FAILED\n" : "all ok\n", fails);
  return fails != 0;
}

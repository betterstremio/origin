/* Exercise the player's gate without a decoder, GPU or network. */
#include "core/seekpreview.h"
#include <assert.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct {
  double seekT, seekCommitAt, hvP;
  struct {
    float v;
  } barA;
  int open, started, closing, failed, isTrailer, liveCh, isHls, isP2p, hvOn, pvNoted;
  const char *type;
  struct {
    int conv;
  } dts;
  const char *url;
  int pvWarm;
  double pvAt;
} P;
static const char *setting, *size, *ready;
static int buffering, touch, settings_reads, freeMb = 300;
__attribute__((unused)) static int plat_mem_free_mb(void) {
  return freeMb;
}
#if SB_SEEK_PREVIEW
static int available;
static char last[160];
static int notes;
int seek_preview_available(void) {
  return available;
}
void seek_preview_note(const char *key, const char *fmt, ...) {
  (void)key;
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(last, sizeof last, fmt, ap);
  va_end(ap);
  notes++;
}
static double waited, waitedAt;
static double ahead;
static int aheads;
void seek_preview_ahead(const char *url, double place, double length) {
  assert(url == P.url && length == 100);
  ahead = place;
  aheads++;
}
int seek_preview_wait(double seconds, double late) {
  waitedAt = seconds;
  waited = late;
  return 1;
}
static const char *warm;
void seek_preview_warm(const char *url) {
  assert(!warm); /* once a play */
  warm = url;
}
#endif
enum { VID_BUFFERING = 1, VID_PLAYING = 2 };
static const char *store_get(const char *k, const char *fallback) {
  if (!strcmp(k, "seekPreviewSize"))
    return size ? size : fallback;
  if (!strcmp(k, "seekPreviewReady"))
    return ready ? ready : fallback;
  if (!strcmp(k, "seekStep"))
    return fallback;
  ++settings_reads;
  assert(!strcmp(k, "seekPreview"));
  return setting ? setting : fallback;
}
static int video_state(void) {
  return buffering;
}
static double clock_s;
static double now_(void) {
  return clock_s;
}
static int form_touch(void) {
  return touch;
}
static double dur(void) {
  return 100;
}
static double at, buffered;
__attribute__((unused)) static double video_buffered_end(void) {
  return buffered;
}
static double video_time(void) {
  return at;
}
static int party, noBar;
static int partyapp_active(void) {
  return party;
}
static int bar_shown(void) {
  return !noBar;
}
static int live_channel(void) { /* (player.c's asks sb_live_play) */
  return !strcmp(P.type, "tv");
}
#include "preview_time.inc"

static void budget_checks(void) {
  assert(sp_limit(0, 0, 1, 0) == SP_LIM_NONE);
  assert(sp_limit(0, SP_BUDGET_MS - 1, SP_BUDGET_READS, SP_BUDGET_BYTES - 1) == SP_LIM_NONE);
  assert(sp_limit(0, SP_BUDGET_MS, 1, 0) == SP_LIM_TIME);
  assert(sp_limit(0, 0, SP_BUDGET_READS + 1, 0) == SP_LIM_READS);
  assert(sp_limit(0, 0, 1, SP_BUDGET_BYTES) == SP_LIM_BYTES);
  /* (the order the reader checks them in) */
  assert(sp_limit(0, SP_BUDGET_MS, SP_BUDGET_READS + 1, SP_BUDGET_BYTES) == SP_LIM_TIME);
  assert(sp_limit(0, 0, SP_BUDGET_READS + 1, SP_BUDGET_BYTES) == SP_LIM_READS);
  /* the index has a budget of its own */
  assert(sp_limit(1, SP_BUDGET_MS, SP_BUDGET_READS + 1, SP_BUDGET_BYTES) == SP_LIM_NONE);
  assert(sp_limit(1, SP_OPEN_MS, 1, 0) == SP_LIM_TIME && sp_limit(1, 0, SP_OPEN_READS + 1, 0) == SP_LIM_READS);
  assert(sp_limit(1, 0, 1, SP_OPEN_BYTES) == SP_LIM_BYTES);
  assert(strcmp(sp_limit_name(SP_LIM_TIME), sp_limit_name(SP_LIM_READS)));
  assert(strcmp(sp_limit_name(SP_LIM_BYTES), sp_limit_name(SP_LIM_NONE)));
  assert(sp_memory_ok(-1, 160) && sp_memory_ok(110, 110) && sp_memory_ok(4096, 110));
  assert(!sp_memory_ok(109, 110) && !sp_memory_ok(0, 1));
  puts("seek previews: budget and memory limits OK");
  /* the pictures made ahead: a minute apart in a short film, over all of a long one, the nearest to the place first */
  assert(sp_ahead_place(0, 600) == 30 && sp_ahead_place(9, 600) == 570 && sp_ahead_place(10, 600) == -1);
  assert(sp_ahead_place(0, 9000) == 150 && sp_ahead_place(SP_AHEAD - 1, 9000) == 8850);
  /* the place of the next press, and the one after; the pause of a fast and of a slow device */
  assert(sp_next_place(0, 0, 600) == 20 && sp_next_place(19.9, 1, 600) == 40 && sp_next_place(20, 0, 600) == 40);
  assert(sp_next_place(585, 0, 600) == -1 && sp_next_place(565, 0, 600) == 580 && sp_next_place(565, 1, 600) == -1);
  assert(sp_next_due(2000, SP_NEXT_FOR_MS - 1) && !sp_next_due(2000, SP_NEXT_FOR_MS) &&
         !sp_next_due(0, SP_NEXT_FOR_MS));
  assert(sp_next_due(SP_NEXT_FAST_MS, 7200000) && !sp_next_due(SP_NEXT_FAST_MS + 1, 7200000));
  assert(sp_ahead_pause(0) == SP_AHEAD_MIN_MS && sp_ahead_pause(900) == 1800 && sp_ahead_pause(2500) == SP_AHEAD_MS);
  assert(sp_ahead_place(-1, 9000) == -1 && sp_ahead_place(SP_AHEAD, 9000) == -1 && sp_ahead_place(0, 0) == -1);
  assert(sp_ahead_next(0, 100, 600) == 1 && sp_ahead_next(2, 100, 600) == 2 && sp_ahead_next(6, 100, 600) == 0);
  assert(sp_ahead_next(~0u, 100, 600) == -1 && sp_ahead_next(0x3ff, 100, 600) == -1 && sp_ahead_next(0, 9, 20) == -1);
  puts("seek previews: the places of the pictures made ahead OK");
}

/* the large layout: the scenes at and beside a place */
static void scene_checks(void) {
  assert(sp_scene(100, 0, 10, 600) == 100 && sp_scene(100, -1, 10, 600) == 90 && sp_scene(100, 1, 10, 600) == 110);
  assert(sp_scene(306, 0, 10, 600) == 310 && sp_scene(304.9, 0, 10, 600) == 300);
  /* the scene beside is what the next press shows: made once */
  for (int step = 5; step <= 30; step += 5)
    for (double t = 0; t < 599; t += .7) {
      int next = sp_scene(t, 1, step, 600), before = sp_scene(t, -1, step, 600), here = sp_scene(t, 0, step, 600);
      assert(here >= 0 && here <= 599 && here % SP_SCENE_S == 0 && fabs(here - t) <= SP_SCENE_S);
      assert(next < 0 || (next > here && next <= 599));
      assert(before < here);
      if (step >= SP_SCENE_S && t + step <= 599)
        assert(next == sp_scene(t + step, 0, step, 600) || next < 0);
    }
  /* a short step: ten seconds apart all the same, or the three would be one picture */
  assert(sp_scene(100, 1, 5, 600) == 110 && sp_scene(100, 1, 30, 600) == 130);
  /* the ends: none, where a press goes nowhere else */
  assert(sp_scene(3, -1, 10, 600) == -1 && sp_scene(8, -1, 10, 600) == 0);
  assert(sp_scene(598, 1, 10, 600) == -1 && sp_scene(598, 0, 10, 600) == 590 && sp_scene(585, 1, 10, 600) == -1);
  assert(!sp_scene(0, 0, 10, 0) && sp_scene(0, 1, 10, 0) == -1);
  puts("seek previews: the scenes of the large layout OK");
}

/* the film waits for its previews: which ones, how many, and when it does not wait any longer */
static void prepare_checks(void) {
  for (double len = 10; len < 9000; len += 47) {
    int n = 0, third = sp_prep_goal(SP_PREP_THIRD, len), last = -1;
    unsigned made = 0;
    while (sp_ahead_place(n, len) >= 0)
      n++;
    assert(sp_prep_goal(SP_PREP_ALL, len) == n && third <= n && !third == !n);
    for (int i = 0; i < n; i++) {
      int k = sp_prep_next(made, len);
      assert(k >= 0 && k < n && !(made >> k & 1));
      if (i && i < third) /* a third of them: every third one, so they are all over the film */
        assert(k == last + 3);
      if (i == third - 1)
        assert(k >= n - 3 && k < n);
      made |= 1u << k;
      last = k;
    }
    assert(sp_prep_next(made, len) == -1 && sp_prep_next(~0u, len) == -1);
  }
  assert(sp_prep_goal(SP_PREP_THIRD, 7200) == 10 && sp_prep_goal(SP_PREP_ALL, 7200) == 30);
  assert(sp_prep_goal(SP_PREP_THIRD, 1320) == 7 && sp_prep_goal(SP_PREP_ALL, 1320) == 22);
  assert(!sp_prep_goal(SP_PREP_ALL, 0) && !sp_prep_goal(SP_PREP_ALL, 20)); /* nothing to wait for */

  assert(sp_prep_state(0, 10, 1, 0, 0, 0, 0) == SP_PREP_WAIT);
  assert(sp_prep_state(10, 10, 1, 0, 0, 0, 0) == SP_PREP_DONE);
  assert(sp_prep_state(28, 30, 0, 0, 1, 0, 0) == SP_PREP_DONE); /* (two came to nothing: there are no others) */
  assert(sp_prep_state(0, 10, 1, 1, 0, 0, 0) == SP_PREP_NONE);
  assert(sp_prep_state(4, 10, 1, 0, SP_PREP_FAILS - 1, 0, 0) == SP_PREP_WAIT);
  assert(sp_prep_state(4, 10, 1, 0, SP_PREP_FAILS, 0, 0) == SP_PREP_FAILED);
  assert(sp_prep_state(4, 10, 1, 0, 0, SP_PREP_MS - 1, SP_PREP_STUCK_MS - 1) == SP_PREP_WAIT);
  assert(sp_prep_state(4, 10, 1, 0, 0, SP_PREP_MS, 0) == SP_PREP_TIME);
  assert(sp_prep_state(4, 10, 1, 0, 0, SP_PREP_STUCK_MS, SP_PREP_STUCK_MS) == SP_PREP_STUCK);
  assert(SP_PREP_STUCK_MS > SP_OPEN_MS + SP_BUDGET_MS); /* the first one: the index, then a picture */

  /* the film's own loading goes first */
  SpLoad f = { 0, 0 };
  assert(sp_film_loads(&f, 100, 30, 5000) == SP_FILM_OK && sp_film_loads(&f, 101, 0, 5000) == SP_FILM_OK);
  assert(sp_film_loads(&f, 102, 1, 5000) == SP_FILM_LOW && sp_film_loads(&f, 111, 1.1, 5000) == SP_FILM_LOW);
  assert(sp_film_loads(&f, 111.5, 2, 5000) == SP_FILM_LOW); /* (it grew) */
  assert(sp_film_loads(&f, 121, 2, 5000) == SP_FILM_LOW && sp_film_loads(&f, 121.5, 2, 5000) == SP_FILM_STALLED);
  assert(sp_film_loads(&f, 122, SP_FILM_S, 5000) == SP_FILM_OK && sp_film_loads(&f, 140, 2, 5000) == SP_FILM_LOW);
  assert(sp_film_loads(&f, 200, 2, 2.5) == SP_FILM_OK); /* (all there is to the end) */
  puts("seek previews: what the film waits for, and when it stops waiting OK");
}

int main(void) {
  budget_checks();
  prepare_checks();
  scene_checks();
  P.type = "movie";
  P.open = P.started = 1;
  P.seekT = 23;
  P.barA.v = 1;
  assert(preview_time() < 0 && !settings_reads && !preview_holds());
#if !SB_SEEK_PREVIEW
  assert(!seek_preview("unused", 23));
  seek_preview_clear();
  seek_preview_begin();
  preview_announce();
  assert(P.pvNoted);
  buffering = VID_PLAYING;
  clock_s = 1;
  preview_warm();
  clock_s = 60;
  preview_warm();
  preview_ahead();
  assert(P.pvWarm);
  puts("seek previews: unsupported target skips settings and decoder OK");
#else
  available = 1;
  assert(preview_time() < 0 && settings_reads == 1);
  assert(!notes); /* (the setting is off: nothing to explain) */
  setting = "true";
  assert(preview_time() == 23 && !notes);
  P.isP2p = 1;
  assert(preview_time() < 0 && notes == 1 && !strcmp(last, "preview skipped: torrent (P2P)"));
  P.isP2p = 0;
  P.isHls = 1;
  assert(preview_time() < 0 && !strcmp(last, "preview skipped: HLS"));
  P.isHls = 0;
  P.dts.conv = 1;
  assert(preview_time() < 0 && !strcmp(last, "preview skipped: converted audio"));
  P.dts.conv = 0;
  P.isTrailer = 1;
  assert(preview_time() < 0 && !strcmp(last, "preview skipped: trailer"));
  P.isTrailer = 0;
  P.liveCh = 1;
  assert(preview_time() < 0 && !strcmp(last, "preview skipped: live TV"));
  P.liveCh = 0;
  P.type = "tv";
  assert(preview_time() < 0 && !strcmp(last, "preview skipped: live TV"));
  P.type = "series";
  buffering = 1;
  assert(preview_time() < 0 && !strcmp(last, "preview skipped: buffering"));
  buffering = 0;
  notes = 0;
  P.closing = 1; /* a play that is ending is not explained */
  assert(preview_time() < 0 && !notes);
  P.closing = 0;
  P.seekT = -1;
  assert(preview_time() < 0);
  P.hvOn = 1;
  P.hvP = .25;
  assert(preview_time() == 25);
  touch = 1;
  assert(preview_time() < 0);
  P.seekT = 42;
  assert(preview_time() == 42);
  setting = "false";
  assert(preview_time() < 0);
  puts("seek previews: default off, explicit toggle, input modes and exclusions OK");

  /* a remote's queued seek waits for its picture, and only where one can be seen */
  assert(!preview_holds());
  setting = "true";
  assert(!preview_holds()); /* (touch) */
  touch = 0;
  P.seekCommitAt = 10;
  clock_s = 10.5;
  assert(preview_holds() && waited == .5 && waitedAt == 42);
  size = "large"; /* (it waits for the picture of the scene that place shows) */
  assert(preview_holds() && waitedAt == 40);
  size = NULL;
  party = 1;
  assert(!preview_holds());
  party = 0;
  noBar = 1;
  assert(!preview_holds());
  noBar = 0;
  P.barA.v = 0;
  assert(!preview_holds());
  P.barA.v = 1;
  at = 97; /* the film could end meanwhile */
  assert(!preview_holds());
  at = 40; /* a short jump: the film would get there first */
  assert(!preview_holds());
  at = 0;
  P.isHls = 1;
  assert(!preview_holds());
  P.isHls = 0;
  assert(preview_holds());
  touch = 1;
  clock_s = 0;
  puts("seek previews: a queued seek waits only for a picture that can be seen OK");

  /* the line at the start of a play: on with the memory, or off with the reason; only with the setting on */
  P.type = "movie";
  P.pvNoted = 0;
  setting = "false";
  notes = 0;
  preview_announce();
  assert(P.pvNoted && !notes);
  P.pvNoted = 0;
  setting = "true";
  preview_announce();
  assert(notes == 1 && !strcmp(last, "preview on (300 MB free)"));
  preview_announce();
  assert(notes == 1); /* once */
  P.pvNoted = 0;
  P.isP2p = 1;
  preview_announce();
  assert(notes == 2 && !strcmp(last, "preview off: torrent (P2P)"));
  P.isP2p = 0;
  P.pvNoted = 0;
  available = 0;
  preview_announce();
  assert(!strcmp(last, "preview off: preview library not in the app"));
  puts("seek previews: the start-of-play line names the verdict OK");

  /* the film's index, read ahead: only with the setting on, after the film has run a while without a wait */
  available = 1;
  P.url = "http://x/film.mkv";
  clock_s = 100;
  buffering = VID_PLAYING;
  preview_warm();
  clock_s += 7;
  buffering = VID_BUFFERING;
  preview_warm();
  buffering = VID_PLAYING;
  clock_s += 2;
  preview_warm();
  assert(!warm && !P.pvWarm);
  clock_s += 8;
  preview_warm();
  assert(P.pvWarm && warm == P.url);
  clock_s += 100;
  preview_warm();
  for (int why = 0; why < 2; why++) {
    warm = NULL;
    P.pvWarm = 0;
    setting = why ? "true" : "false";
    P.isHls = why;
    preview_warm();
    assert(P.pvWarm && !warm);
  }
  P.isHls = 0;
  puts("seek previews: the index is read once, while the film plays OK");

  /* pictures made ahead: once a second at the most, with enough buffered, and only while the film just plays */
  P.seekT = -1;
  at = 40;
  buffered = 54;
  clock_s = 1000;
  touch = 0;
  preview_ahead();
  buffered = 56;
  clock_s += .5;
  preview_ahead();
  assert(!aheads);
  clock_s += .6;
  preview_ahead();
  assert(aheads == 1 && ahead == 40);
  at = 95; /* the end is buffered: there is no more to have */
  buffered = 99.5;
  clock_s += 1;
  preview_ahead();
  assert(aheads == 2);
  for (int why = 0; why < 6; why++) {
    P.pvWarm = why != 0;
    touch = why == 1;
    P.seekT = why == 2 ? 50 : -1;
    buffering = why == 3 ? VID_BUFFERING : VID_PLAYING;
    P.isP2p = why == 4;
    setting = why == 5 ? "false" : "true";
    clock_s += 2;
    preview_ahead();
  }
  assert(aheads == 2);
  /* a phone makes none by itself, but those that were to be ready before the film, it goes on with */
  setting = "true";
  P.isP2p = 0;
  touch = 1;
  for (int i = 0; i < 3; i++) {
    ready = i == 0 ? "off" : i == 1 ? "third" : "all";
    assert(prep_share() == (i == 0 ? SP_PREP_OFF : i == 1 ? SP_PREP_THIRD : SP_PREP_ALL));
    clock_s += 2;
    preview_ahead();
  }
  assert(aheads == 4);
  puts("seek previews: pictures are made ahead only while the film plays with enough buffered OK");
#endif
}

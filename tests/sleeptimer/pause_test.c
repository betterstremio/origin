/* What the sleep timer does to the film when it goes off: the player's own code (cut out by run.sh) over a stand-in for
   the video. A film held by a call or an assistant reads as paused, and goes on by itself unless it is paused */
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "core/sleeptimer.h"

typedef enum { VID_IDLE, VID_LOADING, VID_PLAYING, VID_PAUSED, VID_BUFFERING, VID_ENDED, VID_ERROR } VidState;
static struct {
  int open, closing, live, failed;
  double endGoAt, lastSave;
  struct {
    int autoN, ask;
  } prompt;
} P;
static SleepTimer sleepT;
static int sleepMissed;
static int wants = 1, hold, saves; /* what the viewer wants; what the system does */
static double clock_;
static char said[80];

static VidState video_state(void) {
  return wants && !hold ? VID_PLAYING : VID_PAUSED;
}
static int video_held(void) {
  return wants && hold;
}
static void video_pause(void) {
  wants = 0;
}
static double now_(void) {
  return clock_;
}
static int paused(void) {
  return video_state() == VID_PAUSED;
}
static void save_progress(int force) {
  saves += force;
}
static void toast(const char *t, int ms, const char *icon) {
  (void)ms;
  (void)icon;
  snprintf(said, sizeof said, "%s", t);
}
static const char *T(const char *en) {
  return en;
}
static void show_osd(int row) {
  (void)row;
}
static void sleep_fade_tick(int now) {
  (void)now;
}
static void build_btns(void) {}
#include "sleep_waits.inc"
#include "sleep_away.inc"
#include "sleep_tick.inc"

/* the timer goes off, then a held film is given back; 1 = the film plays on */
static int plays_on(int away, int byHand, int held) {
  memset(&P, 0, sizeof P);
  P.open = P.live = 1;
  said[0] = saves = sleepMissed = 0;
  wants = !byHand;
  hold = held;
  clock_ = 1000;
  sleepT = (SleepTimer){ .mode = 15, .at = 1000, .warned = 1 };
  if (away)
    player_away_save(0);
  else
    sleep_timer_tick();
  hold = 0;
  return !paused();
}
int main(void) {
  for (int away = 0; away < 2; away++) {
    assert(!plays_on(away, 0, 0) && saves == 1 && !sleepMissed);
    assert(!plays_on(away, 0, 1) && saves == 1 &&
           !sleepMissed); /* (a call held it: it does not go on after the call) */
    assert(!plays_on(away, 1, 0) && !saves && sleepMissed); /* (paused by hand: said when it plays again) */
    assert(!plays_on(away, 1, 1) && !saves && sleepMissed);
  }
  assert(!plays_on(0, 0, 1) && !strcmp(said, "Paused by the sleep timer"));
  puts("sleep timer over a held film: all checks passed");
  return 0;
}

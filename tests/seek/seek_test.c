#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct {
  double seekT, seekFrom, seekCommitAt, seekTxtUntil;
  int seekDir, skm, skOn, mode;
  char seekTxt[48];
} P;
static double clock_at, position, duration, sent, tlogTarget, tlogCheckAt;
static const char *step = "10";
static int sends;
static double now_(void) { return clock_at; }
static double dur(void) { return duration; }
static double video_time(void) { return position; }
static void video_seek(double t) { sent = t; sends++; }
static int tlog(void) { return 0; }
static void arm_hide(void) {}
static void resume_drop(void) {}
static const char *store_get(const char *key, const char *fallback) {
  (void)key;
  (void)fallback;
  return step;
}
static const char *translate(const char *text, const char *key, const char *value) {
  static char result[4][32];
  static unsigned slot;
  char *out = result[slot++ % 4];
  (void)text;
  snprintf(out, sizeof result[0], "%s%s", value, key);
  return out;
}
#define T1(text, key, value) translate(text, key, value)
#include "player_seek.inc"

static void reset(double at) {
  memset(&P, 0, sizeof P);
  P.seekT = -1;
  clock_at = 10;
  position = at;
  duration = 1000;
  step = "10";
  sends = 0;
}
static void tap(int dir, double elapsed, double target, const char *label) {
  clock_at += elapsed;
  position += elapsed; /* Playback continues while the seek is queued. */
  seek_by(dir);
  assert(fabs(P.seekT - target) < 0.000001);
  assert(strcmp(P.seekTxt, label) == 0);
  assert(sends == 0);
  assert(fabs(P.seekCommitAt - clock_at - 1.2) < 0.000001);
}
int main(void) {
  reset(100.25);
  tap(1, 0, 110.25, "+10s");
  tap(1, .7, 120.25, "+20s");
  tap(1, .7, 130.25, "+30s");
  commit_seek();
  assert(sends == 1 && sent == 130.25 && P.seekT < 0);
  position = sent + 2;
  sends = 0;
  tap(1, 0, 142.25, "+10s");
  cancel_seek();
  tap(-1, 0, 122.25, "-10s");

  reset(200.5);
  tap(-1, 0, 190.5, "-10s");
  tap(-1, .7, 180.5, "-20s");
  tap(1, .2, 190.5, "-10s");
  tap(1, .2, 200.5, "+0s");
  tap(1, .2, 210.5, "+10s");

  reset(100);
  for (int i = 1; i <= 15; i++) {
    char expected[32];
    if (i >= 6 && i % 6)
      snprintf(expected, sizeof expected, "+%dm %ds", i / 6, (i % 6) * 10);
    else if (i >= 6)
      snprintf(expected, sizeof expected, "+%dm", i / 6);
    else
      snprintf(expected, sizeof expected, "+%ds", i * 10);
    tap(1, .1, 100.1 + i * 10, expected);
  }

  reset(5);
  tap(-1, 0, 0, "-5s");
  tap(-1, .2, 0, "-5s");
  tap(1, .2, 10, "+5s");
  reset(995);
  tap(1, 0, 999, "+4s");
  tap(1, .2, 999, "+4s");
  tap(-1, .2, 989, "-6s");

  reset(100);
  step = "30";
  tap(1, 0, 130, "+30s");
  tap(1, .7, 160, "+1m");
  reset(100);
  step = "0";
  tap(1, 0, 110, "+10s");
  reset(100);
  duration = 0;
  seek_by(1);
  assert(P.seekT < 0 && !P.skOn && sends == 0);
  return 0;
}

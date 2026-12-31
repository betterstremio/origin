/* The app sent to the back while a film loads: it goes on loading on the return, a film that was up stays paused, and a
   stream found meanwhile starts on the return. The player here is a TV's: paused, it never shows its first picture.
   And the place saved when it leaves, as the system may end the app from there on. */
#include "core/stremio.h"
#include "core/video.h"
#include "core/loadwatch.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static struct {
  int open, closing, failed, live, awayHeld, startBack, isTrailer;
  char id[80], vid[80];
  const char *downloadKey;
  double loadAt, lastSave, seekT;
  LoadWatch nl;
  struct {
    int conv;
    double convT0;
  } dts;
  struct {
    int on;
  } r81;
} P;
static double clk = 1;
static double now_(void) {
  return clk;
}
static VidState st;
static int away, loads, saves, party;
static double pos, saved;
VidState video_state(void) {
  return st;
}
void video_play(void) {
  if (st == VID_PAUSED)
    st = VID_PLAYING;
}
void video_pause(void) {
  st = VID_PAUSED;
}
double video_time(void) {
  return pos;
}
double video_reported_time(void) {
  return pos;
}
static double dur(void) {
  return 6000;
}
static int live_channel(void) {
  return 0;
}
static int clip_suspect(void) {
  return 0;
}
static int r81_place_sure(void) {
  return 1;
}
static int partyapp_active(void) {
  return party;
}
static void downloads_save_position(const char *key, double sec) {
  (void)key;
  saves++;
  saved = sec;
}
static Item lib_item(void) {
  Item it = { 0 };
  return it;
}
void lib_set_progress(const char *id, const Item *it, const char *vid, double ms, double durMs, int push) {
  (void)id, (void)it, (void)vid, (void)durMs, (void)push;
  saves++;
  saved = ms / 1000;
}
static void save_leaving(void);
static int place_moved(void);
__attribute__((unused)) static int app_away(void) {
  return away;
}
#include "away_hold.inc"
#include "away_save.inc"
#include "away_start.inc"
loads++;
st = VID_LOADING;
}
static void tick(void) {
#include "away_tick.inc"
  if (st == VID_PLAYING)
    P.live = 1;
}
static void open_film(void) {
  P.open = 1;
  P.closing = P.failed = P.live = P.awayHeld = P.startBack = 0;
  P.lastSave = 0;
  st = VID_IDLE;
  loads = saves = away = party = 0;
  snprintf(P.id, sizeof P.id, "tt1");
  P.seekT = -1;
  pos = 0;
  saved = -1;
}

int main(void) {
  open_film(); /* still loading */
  start_video();
  assert(loads == 1 && player_away() && st == VID_PAUSED && saves == 1);
  tick();
  assert(!P.live);
  player_back();
  tick();
  assert(P.live);

  assert(player_away() && st == VID_PAUSED); /* up: paused until Play */
  player_back();
  assert(st == VID_PAUSED);

  open_film(); /* paused by the viewer: left alone */
  P.live = 1;
  st = VID_PAUSED;
  pos = 222; /* (after a jump: the place chosen, not the one where it was paused) */
  assert(!player_away() && saves == 1 && saved == 222);
  player_back();
  assert(!player_away() && saves == 1); /* (not again: another device may have gone on meanwhile) */
  player_back();
  assert(st == VID_PAUSED);

  open_film(); /* a jump that still waits for more presses: its place is saved, and it waits on */
  P.live = 1;
  pos = 100;
  P.seekT = 900;
  st = VID_PLAYING;
  assert(player_away() && saved == 900 && P.seekT == 900);
  st = VID_PAUSED;
  P.seekT = 40;
  assert(!player_away() && saved == 40);
  party = 1; /* (in a party it may not be done) */
  assert(!player_away() && saved == 100);
  party = 0;
  P.loadAt = 50; /* a place asked at the load and not reached yet: the saved one stays */
  saves = 0;
  assert(!player_away() && !saves);
  P.loadAt = 0;
  P.downloadKey = "k";
  P.seekT = 700;
  assert(!player_away() && saved == 700);
  P.downloadKey = NULL;

  open_film(); /* failed, or closed, while away */
  start_video();
  player_away();
  P.failed = 1;
  player_back();
  assert(st == VID_PAUSED);
  P.failed = 0;
  player_back(); /* (said once) */
  assert(st == VID_PAUSED);

  open_film(); /* a converted stream's wait starts over: the time away is not the TV's */
  start_video();
  P.dts.conv = 2;
  P.dts.convT0 = clk = 10;
  player_away();
  clk = 4000;
  player_back();
  assert(P.dts.convT0 == 4000 && st == VID_PLAYING);
  P.dts.conv = 0;

  open_film(); /* and so does the TV's own wait for a first picture */
  start_video();
  clk = 100;
  lw_reset(&P.nl);
  assert(!lw_tick(&P.nl, clk, 1, 0, 0));
  player_away();
  clk += LW_MAX_S + 10;
  player_back();
  assert(!lw_tick(&P.nl, clk, 1, 0, 0));
  assert(lw_tick(&P.nl, clk + LW_MAX_S + 1, 1, 0, 0)); /* (still given up when nothing comes) */

  open_film(); /* its stream is found while away */
  assert(!player_away());
  away = 1;
  start_video();
#if SB_WINDOWED
  assert(loads == 1); /* (a desktop's film plays on behind the other windows) */
#else
  assert(!loads);
  away = 0;
  player_back();
  tick();
  assert(loads == 1);
  tick();
  assert(loads == 1);
#endif
  puts(SB_WINDOWED ? "away while loading: a desktop window OK" : "away while loading: a TV or a phone OK");
  return 0;
}

/* A phone's jump before the picture runs, and its videos without a title id (src/screens/player.c: start_at,
   player_play_at and the start of open_title, taken from it by run.sh). */
#include "core/stremio.h"
#include "screens/player.h"
#include <stdio.h>
#include <string.h>

static struct {
  int open, started, didResume, season, episode, locked, menu, scrub;
  int rateI;
  char id[64], vid[80], name[64], poster[64], bg[64], logo[64], epTitle[64], year[8], genre[32];
  double startAt, loadAt;
  cJSON *meta, *videos;
  struct {
    double deferUntil;
  } dts;
} P;
static char resumeMsg[64];
static int live, castOpen, autoPick, autoFromStart;
static double jumped, asked;
static int video_live(void) {
  return live;
}
static void video_seek(double s) {
  jumped = s;
}
static void video_set_rate(float r) {
  (void)r;
}
static void cancel_seek(void) {}
static void resume_drop(void) {
  P.loadAt = 0;
}
static int kids_active(void) {
  return 0;
}
static int iptv_allowed(const char *id) {
  (void)id;
  return 1;
}
static void open_title(const char *type, const char *id, int local) {
  (void)type, (void)local;
#include "cast_open.inc"
  snprintf(P.id, sizeof P.id, "%s", id);
}
static void play_stream(const Stream *s, const char *vid, double at) {
  (void)s;
  P.open = 1;
  snprintf(P.vid, sizeof P.vid, "%s", vid);
  asked = at;
}
#include "cast_player.inc"

static int failed;
static void ok(const char *what, int good) {
  printf("%s %s\n", good ? "ok  " : "FAIL", what);
  failed += !good;
}
static void loading(double place) { /* a film on its way, its load asked for at the place kept */
  memset(&P, 0, sizeof P);
  live = 0;
  jumped = -1;
  P.open = P.started = 1;
  P.didResume = place > 0;
  P.loadAt = place;
  snprintf(resumeMsg, sizeof resumeMsg, "Resuming from");
}

int main(void) {
  loading(0);
  P.started = 0;
  start_at(900);
  ok("nothing loaded yet: the load starts there", P.startAt == 900 && !P.didResume && jumped < 0);
  start_at(0);
  ok("0 is the beginning, not the place kept", P.startAt < 0);
  loading(0);
  P.dts.deferUntil = 5;
  start_at(0);
  ok("a load held back for the sound: the same", P.startAt < 0 && jumped < 0);
  loading(600);
  start_at(900);
  ok("loading at another place: the jump at the first picture", P.startAt == 900 && !P.didResume && !P.loadAt);
  ok("and no \"Resuming from\" the old one", !resumeMsg[0]);
  loading(600);
  start_at(0);
  ok("to the beginning too", P.startAt > 0 && P.startAt < 1 && !P.didResume);
  loading(600);
  live = 1;
  start_at(900);
  ok("the first picture is there: the jump now, once", jumped == 900 && P.didResume);

  Stream s;
  memset(&s, 0, sizeof s);
  memset(&P, 0, sizeof P);
  player_play_at(&s, "movie", PLAYER_NO_TITLE, PLAYER_NO_TITLE, 0);
  ok("a video without an id starts at its beginning", asked < 0);
  snprintf(P.name, sizeof P.name, "Holiday");
  snprintf(P.poster, sizeof P.poster, "p");
  P.rateI = 3;
  open_title("movie", PLAYER_NO_TITLE, 0);
  ok("the next one keeps nothing of it", !P.name[0] && !P.poster[0] && !P.vid[0] && !P.rateI);
  player_play_at(&s, "movie", PLAYER_NO_TITLE, PLAYER_NO_TITLE, 40);
  ok("or where the phone says", asked == 40);
  player_play_at(&s, "movie", "tt1", "tt1", 0);
  ok("a title: where it was left", asked == 0);
  snprintf(P.name, sizeof P.name, "Film");
  open_title("movie", "tt1", 0);
  ok("the same title again keeps its name", !strcmp(P.name, "Film"));
  printf(failed ? "%d FAILED\n" : "all passed\n", failed);
  return failed != 0;
}

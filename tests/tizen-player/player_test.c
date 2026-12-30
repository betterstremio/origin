/* The Samsung player (src/platform/tizen/video_tizen.c) with a made-up media player of the TV (player.h): one order of
   events in each case. A number as the argument runs that case alone */
void *sbh_native_window(void);
#include "platform/tizen/video_tizen.c"
#include "player.h"
Uint32 SDL_GetTicks(void) {
  return (Uint32)fk_t();
}
double clock_now(void) {
  return fk_t() / 1000;
}
const char *log_url(const char *u, char *b, size_t n) {
  snprintf(b, n, "-");
  return b;
}
const char *log_player_message(const char *t) {
  return t;
}
void sbh_drawable(int *w, int *h) {
  *w = 1920;
  *h = 1080;
}
void *sbh_native_window(void) {
  return (void *)1;
}
int hproxy_url(const char *u, const char *a, const char *b, char *o, size_t n) {
  snprintf(o, n, "http://127.0.0.1:1/p?%s", u);
  return 1;
}
int net_pipe_sync(const char *u, const char *hdrs, int head, NetHdrSink hd, NetSink sink, void *ud, int stallSec) {
  usleep(30000);
  return 206;
}
static const char *NM[] = { "IDLE", "LOADING", "PLAYING", "PAUSED", "BUFFERING", "ENDED", "ERROR" };
static int bad;
static void run(int ms) {
  double e = fk_t() + ms;
  while (fk_t() < e) {
    video_pump();
    usleep(8000);
  }
}
static double tv(void) {
  return fk_pos(fkNow) / 1000;
}
static void say(const char *w) {
  printf("    %-46s app: %-9s %7.1f s settling %d live %d | TV: state %d %7.1f s\n", w, NM[video_state()], video_time(),
         video_settling(), video_live(), fkNow ? fkNow->state : 0, fkNow ? tv() : 0);
}
static void ok(const char *w, int g) {
  printf("  %s %s\n", g ? "ok  " : "FAIL", w);
  bad += !g;
}
static void film(const char *t) {
  printf("\n%s\n", t);
  FK.prepMs = 300;
  FK.seekMs = 700;
  FK.callMs = 0;
  FK.noSeekCb = 0;
  FK.lenMs = 7200000;
  FK.nSeekRefused = FK.nBadStart = FK.noJumps = 0;
}
#define CASE(n, t)        \
  if (!only || only == n) \
    for (int once = (film(#n ". " t), 1); once; once = 0, video_unload(), run(300))
int main(int argc, char **argv) {
  int only = argc > 1 ? atoi(argv[1]) : 0;
  setvbuf(stdout, NULL, _IOLBF, 0);
  fk_fill();
  CASE(1, "normal play, pause, play") {
    video_load("https://a/f.mkv");
    run(1500);
    say("playing");
    ok("plays", video_state() == VID_PLAYING && video_live());
    video_pause();
    run(300);
    ok("paused", video_state() == VID_PAUSED && fkNow->state == 4);
    video_play();
    run(400);
    ok("plays on", video_state() == VID_PLAYING && fkNow->state == 3);
  }
  CASE(2, "resume at 600 s") {
    video_load_at("https://a/f.mkv", 600);
    run(2500);
    say("playing");
    ok("at the place", fabs(video_time() - tv()) < 1 && tv() > 599);
  }
  CASE(3, "a second jump while the first is on its way (2 s a jump, as measured in video_tizen.c)") {
    FK.seekMs = 2000;
    video_load("https://a/f.mkv");
    run(1500);
    video_seek(600);
    run(1300);
    say("first jump on its way");
    video_seek(1200);
    run(300);
    say("second asked");
    run(1500);
    say("first done");
    run(5000);
    say("5 s on");
    run(6000);
    say("11 s on");
    ok("the film is where the viewer asked (1200 s)", fabs(tv() - 1210) < 15);
    ok("no jump refused", !FK.nSeekRefused);
  }
  CASE(4, "jump while it prepares, twice") {
    video_load("https://a/f.mkv");
    run(100);
    video_seek(300);
    run(50);
    video_seek(900);
    run(3000);
    say("after");
    ok("at 900", fabs(tv() - 901) < 5);
  }
  CASE(5, "pause while it prepares, then play") {
    video_load("https://a/f.mkv");
    run(100);
    video_pause();
    run(800);
    say("prepared, paused");
    video_play();
    run(900);
    say("play");
    ok("plays", video_state() == VID_PLAYING && fkNow->state == 3 && video_live());
  }
  CASE(6, "Home pressed while the film loads, and back; no frames while away") {
    video_load("https://a/f.mkv");
    run(100);
    say("loading");
    video_pause_now(); /* the host's thread; the app's loop is parked */
    usleep(200000);
    /* back: both events in one turn of the loop; app_away_tick runs player_away() and then player_back() */
    VidState s = video_state();
    int runs = s == VID_PLAYING || s == VID_BUFFERING || s == VID_LOADING;
    if (runs)
      video_pause();
    if (runs)
      video_play();
    run(3000);
    say("3 s after the return");
    ok("the film goes on loading and plays", video_state() == VID_PLAYING);
  }
  CASE(7, "end of the film, then a jump back") {
    FK.lenMs = 2000;
    video_load("https://a/f.mkv");
    run(3500);
    say("ended");
    ok("ended", video_state() == VID_ENDED);
    video_seek(0.5);
    run(1200);
    say("a jump back after the end");
    ok("the state leaves ENDED", video_state() != VID_ENDED);
  }
  CASE(8, "a connection error in the middle of an https film, Spanish sound chosen") {
    video_load("https://a/f.mkv");
    run(1500);
    video_seek(600);
    run(1500);
    video_select_audio(1);
    run(400);
    ok("Spanish", fkNow->track == 1);
    fk_error((int)0xfe6c0026);
    run(2500);
    say("after the error");
    ok("goes on at the place", video_state() == VID_PLAYING && tv() > 598);
    ok("still in Spanish", fkNow->track == 1);
    printf("      (the app says track %d plays; the TV plays %d)\n", video_audio_current(), fkNow->track);
  }
  CASE(9, "error before the first picture, http") {
    FK.prepMs = 5000;
    video_load("http://a/f.mkv");
    run(200);
    fk_error((int)0xfe6c0024);
    run(300);
    say("error");
    ok("error told", video_state() == VID_ERROR);
  }
  CASE(10, "two loads in quick succession, late words of the first") {
    video_load("https://a/one.mkv");
    run(150);
    FkP *one = fkNow;
    video_load_at("https://a/two.mkv", 60);
    if (one && one->errCb)
      one->errCb((int)0xfe6c0026, one->errU);
    if (one && one->endCb)
      one->endCb(one->endU);
    run(2500);
    say("second");
    ok("the second plays", video_state() == VID_PLAYING && strstr(FK.uris[fkNow->id & 15], "two") && tv() > 59);
  }
  CASE(11, "the source stops, then comes back") {
    video_load("https://a/f.mkv");
    run(1500);
    fk_buffer(0);
    run(600);
    say("source stopped");
    ok("buffering", video_state() == VID_BUFFERING);
    fk_buffer(40);
    run(300);
    fk_buffer(100);
    run(900);
    say("back");
    ok("plays", video_state() == VID_PLAYING);
  }
  CASE(12, "pause while buffering, buffering ends, play") {
    video_load("https://a/f.mkv");
    run(1500);
    fk_buffer(0);
    run(400);
    video_pause();
    run(300);
    fk_buffer(100);
    run(300);
    ok("stays paused", video_state() == VID_PAUSED);
    video_play();
    run(900);
    say("play");
    ok("plays", video_state() == VID_PLAYING);
  }
  CASE(13, "buffering during a jump") {
    video_load("https://a/f.mkv");
    run(1500);
    video_seek(600);
    run(100);
    fk_buffer(10);
    run(500);
    say("in the jump");
    fk_buffer(100);
    run(1500);
    say("after");
    ok("plays at 600", video_state() == VID_PLAYING && tv() > 599);
  }
  CASE(14, "three quick jumps (Instant seeking), 0.4 s apart, 2 s each") {
    FK.seekMs = 2000;
    video_load("https://a/f.mkv");
    run(1500);
    video_seek_now(20, 1);
    run(400);
    video_seek_now(30, 1);
    run(400);
    video_seek_now(40, 1);
    run(6000);
    say("after");
    ok("at 40", fabs(tv() - 44) < 5);
  }
  CASE(15, "a jump that takes 13 s (slow source)") {
    FK.seekMs = 13000;
    video_load("https://a/f.mkv");
    run(1500);
    video_seek(3000);
    run(10500);
    say("10.5 s on");
    ok("still on its way or there", video_time() > 2990);
    run(4000);
    say("14.5 s on");
  }
  CASE(16, "pause and play in quick succession, slow calls") {
    video_load("https://a/f.mkv");
    run(1500);
    FK.callMs = 200;
    for (int i = 0; i < 4; i++) {
      video_pause();
      run(30);
      video_play();
      run(30);
    }
    run(2000);
    say("after");
    ok("plays", video_state() == VID_PLAYING && fkNow->state == 3);
    ok("no start refused", !FK.nBadStart);
  }
  CASE(17, "the sleep timer's fade behind a slow jump, then pause, play") {
    video_load("https://a/f.mkv");
    run(1500);
    FK.callMs = 600;
    video_seek(100);
    run(20);
    video_set_volume(0, 100);
    run(150);
    video_pause();
    run(20);
    video_play();
    run(3000);
    say("after");
    ok("plays", video_state() == VID_PLAYING && fkNow->state == 3);
  }
  CASE(18, "a chosen sound, the stream and its second try fail, then another film") {
    video_load("https://a/f.mkv");
    run(1500);
    video_select_audio(1);
    run(300);
    FkP *first = fkNow;
    fk_error((int)0xfe6c0026);
    for (int i = 0; i < 300 && fkNow == first; i++)
      run(8);
    run(60);
    fkNow->prepAt = 0;
    fk_error((int)0xfe6c0026);
    run(300);
    say("both failed");
    video_unload();
    run(300);
    video_load("https://b/other.mkv");
    run(1500);
    ok("the other film keeps its own first track", video_state() == VID_PLAYING && fkNow->track == 0);
  }
  CASE(19, "a source that refuses every jump, resumed at 600 s") {
    FK.noJumps = 1;
    video_load_at("https://a/f.mkv", 600);
    run(13000);
    say("13 s on");
    ok("it plays from where it is", video_state() == VID_PLAYING && video_live() && !video_settling());
  }
  printf(bad ? "\ntizen-player: %d FAILED\n" : "\ntizen-player: all passed\n", bad);
  return bad != 0;
}

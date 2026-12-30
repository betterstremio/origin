#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct {
  int loaded, seeking, seekSeen, mpvSeeks;
  unsigned seekAt;
  double t;
} S;
static struct {
  int on;
  double off, dur;
  char base[4096];
} timed;
static double seekTarget = -1, sent;
static int seekSent, seekExact, commands;
static char flags[32];
enum { R_OTHER = 2, SEEK_REFUSED_MS = 2000 };
static unsigned ticks;
static unsigned SDL_GetTicks(void) {
  return ticks;
}
static void start_load(const char *url, double at) {
  (void)url;
  (void)at;
  assert(0);
}
static void cmd(int tag, const char **args) {
  assert(tag == R_OTHER && !strcmp(args[0], "seek") && !args[3]);
  sent = strtod(args[1], NULL);
  snprintf(flags, sizeof flags, "%s", args[2]);
  commands++;
}
#include "platform_seek_api.inc"
static void pump(void) {
#include "platform_seek_pump.inc"
}
int main(void) {
  video_seek_now(10, 1);
  pump();
  assert(commands == 0 && video_time() == 10);
  S.loaded = 1;
  pump();
  assert(commands == 1 && sent == 10 && !strcmp(flags, "absolute+exact"));
  assert(video_time() == 10 && S.seeking);
  S.t = 10;
  S.seeking = 0;
  pump();
  assert(seekTarget < 0 && video_time() == 10);

  video_seek_now(20, 1);
  video_seek_now(30, 1);
  pump();
  assert(commands == 2 && sent == 30 && !strcmp(flags, "absolute+exact"));
  video_seek_now(40, 1);
  S.seeking = 0; /* The older seek's completion cannot clear a target not yet sent. */
  pump();
  assert(commands == 3 && sent == 40 && video_time() == 40);
  assert(!strcmp(flags, "absolute+exact"));

  video_seek(50);
  pump();
  assert(commands == 4 && sent == 50 && !strcmp(flags, "absolute"));
  video_seek_now(60, 0);
  pump();
  assert(commands == 5 && sent == 60 && !strcmp(flags, "absolute"));

  /* a seek mpv began may take its time */
  S.seeking = S.mpvSeeks = S.seekSeen = 1;
  ticks += 30000;
  pump();
  assert(video_time() == 60 && S.seeking);
  /* another one while it lasts: mpv says nothing new, and it is not taken for refused */
  video_seek(70);
  pump();
  ticks += 30000;
  pump();
  assert(video_time() == 70 && S.seeking);
  S.seeking = S.mpvSeeks = 0;
  pump();
  S.t = 70;
  /* one it never began (a stream that cannot be moved in): the clock goes back to the picture's place */
  video_seek(500);
  pump();
  ticks += 1000;
  pump();
  assert(video_time() == 500);
  ticks += 1001;
  pump();
  assert(video_time() == 70 && !S.seeking && seekTarget < 0);
  return 0;
}

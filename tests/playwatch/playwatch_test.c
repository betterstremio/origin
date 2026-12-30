/* core/playwatch.h: a Play after a long pause or a return that brings nothing is found, everything else is left alone
 */
#include "core/playwatch.h"
#include <assert.h>
#include <stdio.h>

static PlayWatch w;
static double now;
static PwSeen s;
static int again, over, asleep;
static void start(void) {
  pw_reset(&w);
  memset(&s, 0, sizeof s);
  s.pictures = -1;
  s.place = 600;
  s.buffered = 660;
  now = 100;
  again = over = asleep = 0;
}
/* sec seconds at 60 frames; rate: how fast the clock runs, fill: how fast the buffer grows */
static void run(double sec, double rate, double fill) {
  for (int i = 0; i < (int)(sec * 60); i++) {
    now += 1 / 60.0;
    s.place += rate / 60;
    s.buffered += fill / 60;
    PwWhat r = pw_tick(&w, now, &s);
    again += r == PW_AGAIN;
    over += r == PW_GIVE_UP;
    asleep += r == PW_ASLEEP;
  }
}
static void pause_for(double sec) {
  s.paused = 1;
  run(sec, 0, 0);
  s.paused = 0;
}
int main(void) {
  /* a film that goes on: nothing, however long the pause */
  start();
  run(20, 1, 1);
  pause_for(3600);
  run(60, 1, 1);
  assert(!again && !over && !w.on);

  /* a picture that stands still with no pause before it, or after a short one, is not this watch's */
  start();
  run(60, 0, 0);
  pause_for(5);
  run(60, 0, 0);
  assert(!again);

  /* the clock stands still after a long pause: loaded again after 12 s, twice, then given up, once */
  start();
  run(5, 1, 1);
  pause_for(PW_PAUSE_S + 1);
  run(PW_STILL_S - 0.5, 0, 0);
  assert(!again);
  run(1, 0, 0);
  assert(again == 1);
  s.waiting = 1; /* the load, which brings nothing either */
  run(PW_WAIT_S - 2, 0, 0);
  assert(again == 1);
  run(3, 0, 0);
  assert(again == 2 && !over);
  run(PW_WAIT_S + 1, 0, 0);
  assert(again == 2 && over == 1);
  run(300, 0, 0);
  assert(again == 2 && over == 1);

  /* the first load plays: the watch ends, and the next long pause has its two tries again */
  start();
  pause_for(40);
  run(13, 0, 0);
  assert(again == 1);
  s.waiting = 1;
  s.place = s.buffered = 0;
  run(4, 0, 0);
  s.place = 600; /* (it begins at its place) */
  s.waiting = 0;
  run(5, 1, 1);
  assert(again == 1 && !w.on && !w.tries);
  pause_for(40);
  run(13, 0, 0);
  assert(again == 2 && w.tries == 1);

  /* back in front: the next Play is watched after any pause, also of a film that was held as the app left */
  start();
  run(5, 1, 1);
  pw_back(&w);
  run(13, 0, 0);
  assert(again == 1);
  start();
  run(5, 1, 1);
  pw_back(&w);
  pause_for(2);
  run(13, 0, 0);
  assert(again == 1);

  /* paused again before it ran: no load while it is paused, and the next Play is watched afresh */
  start();
  pause_for(40);
  run(10, 0, 0);
  pause_for(300);
  assert(!again);
  run(11, 0, 0);
  assert(!again);
  run(2, 0, 0);
  assert(again == 1);

  /* a slow source: it buffers and keeps filling, however slowly */
  start();
  pause_for(40);
  s.waiting = 1;
  run(80, 0, 0.1);
  s.waiting = 0;
  run(5, 1, 0.1);
  assert(!again && !w.on);

  /* one that sends nothing at all is asked again */
  start();
  pause_for(40);
  s.waiting = 1;
  run(39, 0, 0);
  assert(!again);
  run(2, 0, 0);
  assert(again == 1);

  /* short waits that come and go do not add up to a still clock */
  start();
  pause_for(40);
  for (int i = 0; i < 6; i++) {
    s.waiting = 1;
    run(3, 0, 1);
    s.waiting = 0;
    run(0.5, 1, 1);
  }
  assert(!again);

  /* a jump right after Play: its landing is not the film playing, and its wait is no still clock */
  start();
  pause_for(40);
  s.waiting = 1;
  s.place = 3000;
  run(20, 0, 0);
  s.waiting = 0;
  run(0.5, 0, 0);
  assert(!again && w.on);
  run(12, 0, 0);
  assert(again == 1);
  start();
  pause_for(40);
  s.place = 60; /* backwards */
  run(3, 1, 1);
  assert(!again && !w.on);

  /* a clock run on between two reports and pulled back by each (up to a second) is a still one */
  start();
  pause_for(40);
  for (int i = 0; i < 13; i++) {
    run(0.99, 1, 0);
    s.place -= 0.99;
  }
  assert(again == 1);

  /* the time runs, with sound, but no new picture comes; and pictures that do come */
  start();
  s.pictures = 500;
  pause_for(40);
  run(13, 1, 1);
  assert(again == 1);
  start();
  s.pictures = 500;
  pause_for(40);
  run(0.1, 1, 1);
  s.pictures = 501;
  run(3, 1, 1);
  assert(!w.on);

  /* a live channel, a party, a film that ended: nothing is watched, and nothing is left over from before */
  start();
  pause_for(40);
  run(5, 0, 0);
  s.off = 1;
  run(60, 0, 0);
  s.off = 0;
  run(60, 0, 0);
  assert(!again);
  start();
  s.off = 1;
  pause_for(400);
  run(60, 0, 0);
  assert(!again);

  /* its stream is being found: that time does not count */
  start();
  pause_for(40);
  s.hold = 1;
  run(200, 0, 0);
  s.hold = 0;
  run(11, 0, 0);
  assert(!again);
  run(2, 0, 0);
  assert(again == 1);

  /* the player's error while the film is paused, seconds or an hour into it: asleep, never an error page */
  start();
  run(5, 1, 1);
  s.paused = 1;
  run(2, 0, 0);
  s.paused = 0;
  s.failed = 1;
  run(1, 0, 0);
  assert(asleep == 60 && !again);
  s.failed = 0;
  pw_wake(&w);
  s.waiting = 1;
  s.place = s.buffered = 0;
  run(41, 0, 0);
  assert(again == 1);

  /* an error that answers Play after a long pause: loaded again at once, twice; the third is the film's error */
  start();
  pause_for(40);
  run(0.1, 0, 0);
  s.failed = 1;
  run(1 / 60.0 + 0.001, 0, 0);
  assert(again == 1);
  run(1, 0, 0);
  assert(again == 2 && !over && !asleep);

  /* an error while it plays, or right after a short pause, is the film's */
  start();
  run(60, 1, 1);
  s.failed = 1;
  run(5, 0, 0);
  assert(!again && !over && !asleep);

  /* the system takes its decoder for another app while it plays: asleep until Play, and that load is watched */
  start();
  run(60, 1, 1);
  s.failed = s.taken = 1;
  run(1 / 60.0 + 0.001, 0, 0);
  assert(asleep >= 1 && !again);
  s.failed = s.taken = 0;
  s.paused = 1; /* (as film_state() says it) */
  run(600, 0, 0);
  s.paused = 0;
  pw_wake(&w);
  s.waiting = 1;
  s.place = s.buffered = 0;
  run(41, 0, 0);
  assert(again == 1);
  s.taken = s.failed = 1; /* (taken again: not loaded in a circle) */
  s.waiting = 0;
  again = asleep = 0;
  run(1, 0, 0);
  assert(!again && asleep);
  s.taken = 0;

  /* the app busy (or the computer asleep) for minutes between two frames: a second at most */
  start();
  pause_for(40);
  run(1, 0, 0);
  now += 600;
  run(5, 0, 0);
  assert(!again);
  puts("playwatch: all passed");
  return 0;
}

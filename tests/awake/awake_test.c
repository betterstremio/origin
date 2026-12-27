/* The app open for days: core/sync.c with a made-up account, screen and clocks. */
#include "core/app.h"
#include "core/clock.h"
#include "core/nuvio.h"
#include "core/stprof.h"
#include "core/stremio.h"
#include "core/sync.h"
#include "platform/plat.h"
#include "screens/board.h"
#include "screens/player.h"
#include "ui/img.h"
#include <SDL2/SDL.h>
#undef NDEBUG
#include <assert.h>
#include <stdio.h>

/* ---- the clocks: wall and awake go on together, but for a sleep ---- */
static double wall = 1.8e9, awake = 5; /* seconds */
time_t test_time(time_t *t) {
  if (t)
    *t = (time_t)wall;
  return (time_t)wall;
}
Uint64 SDL_GetPerformanceFrequency(void) {
  return 1000000000u;
}
Uint64 SDL_GetPerformanceCounter(void) {
  return (Uint64)((awake + 1000) * 1e9);
}
Uint32 SDL_GetTicks(void) {
  return (Uint32)(Uint64)(awake * 1000);
}
/* ---- the app ---- */
Scr SCR = SCR_HOME;
int app_splash_done = 1;
static double now, idle = 100;
static int film, away, nuvio, homeOld, invalidated, rebuilt, addonsChanged, told, placeAsked;
double app_now(void) {
  return now;
}
float app_idle(void) {
  return (float)idle;
}
int app_away(void) {
  return away;
}
void app_away_set(int on) {
  away = on;
}
void app_go(Scr s, const void *p, int replace) {}
void toast(const char *msg, int ms, const char *icon) {
  told++;
}
const char *T(const char *s) {
  return s;
}
int player_open(void) {
  return film;
}
void player_library_came(void) {
  placeAsked++;
}
void board_invalidate(void) {
  invalidated++;
}
void board_invalidate_all(void) {}
void board_addons_changed(void) {
  addonsChanged++;
}
void board_kinds_stale(void) {}
int board_home_old(void) {
  return homeOld && sync_library_awaited() < 0;
}
void board_rebuild(void) {
  rebuilt++;
  homeOld = 0;
}
void img_background(void) {}
int device_kids_active(void) {
  return 0;
}
int sp_local_only(void) {
  return 0;
}
static SDL_EventFilter watch;
void SDL_AddEventWatch(SDL_EventFilter f, void *ud) {
  watch = f;
}
int plat_lifecycle(const SDL_Event *e) {
  return e->type == SDL_APP_DIDENTERFOREGROUND ? 1 : 0;
}
/* ---- the account ---- */
static int network = 1, libAsks, addonAsks, libNew, addonsNew;
static double answered = -1;
int acct_is_nuvio(void) {
  return nuvio;
}
int acct_restore_kept(void) {
  return 0;
}
int sb_signed_in(void) {
  return 1;
}
void nv_tick(void) {}
int nv_session_lost(void) {
  return 0;
}
int nv_logout(void) {
  return 1;
}
int nv_addons_pending(void) {
  return 0;
}
void sb_pull_library(void (*cb)(int, void *), void *ud) {
  libAsks++;
  if (network)
    answered = clock_now();
  cb(network && libNew, ud);
  libNew &= !network;
}
double sb_lib_answered(void) {
  return answered;
}
unsigned sb_lib_sync_age(void) {
  return answered < 0 ? 0xffffffffu : (unsigned)((clock_now() - answered) * 1000);
}
void sb_sync_addons(void (*cb)(int, void *), void *ud) {
  addonAsks++;
  cb(!network ? -1 : addonsNew, ud); /* (-1: no answer) */
  addonsNew &= !network;
}
/* ---- */
static void run(double secs) { /* ten frames a second */
  for (int i = 0; i < (int)(secs * 10 + 0.5); i++) {
    wall += 0.1;
    awake += 0.1;
    now = clock_now();
    sync_tick();
  }
}
static void run_slowly(double secs) { /* a frame every half second, as at rest */
  for (int i = 0; i < (int)(secs * 2 + 0.5); i++) {
    wall += 0.5;
    awake += 0.5;
    now = clock_now();
    sync_tick();
  }
}
static void zero(void) {
  libAsks = addonAsks = invalidated = rebuilt = addonsChanged = told = placeAsked = 0;
}
static void focus(int on) {
  SDL_Event e = { .type = SDL_WINDOWEVENT };
  e.window.event = on ? SDL_WINDOWEVENT_FOCUS_GAINED : SDL_WINDOWEVENT_FOCUS_LOST;
  watch(NULL, &e);
}

static void test_start(void) {
  now = clock_now();
  sync_init();
  run(3);
  assert(libAsks == 1 && addonAsks == 1 && !rebuilt && !told);
}
/* a Mac or Linux computer: its own clock stands still; Windows: both go on */
static void test_sleep(void) {
  for (int windows = 0; windows < 2; windows++) {
    run(100);
    zero();
    wall += 9 * 3600;
    awake += windows ? 9 * 3600 : 0;
    idle = 0; /* (its viewer is at it already) */
    libNew = 1;
    run(0.2);
    assert(libAsks == 1 && addonAsks == 1 && placeAsked == 1); /* at once */
    run(20);
    assert(libAsks == 1 && addonAsks == 1 && rebuilt == 1 && !told);
    idle = 100;
  }
}
/* the network comes back some seconds after the computer: asked until it answers, the addons after that */
static void test_no_network_yet(void) {
  run(100);
  zero();
  network = 0;
  libNew = addonsNew = homeOld = 1;
  wall += 9 * 3600;
  run(9);
  assert(libAsks == 3 && !addonAsks && sync_library_awaited() > 8 && !rebuilt); /* after 0, 2 and 6 s */
  network = 1;
  run(20);
  assert(libAsks == 4 && addonAsks == 1 && sync_library_awaited() < 0 && !homeOld && addonsChanged == 1 && told == 1);
  /* no network for hours: not asked without an end */
  zero();
  network = 0;
  wall += 9 * 3600;
  idle = 0;
  run_slowly(3600);
  assert(libAsks > 5 && libAsks < 25 && sync_library_awaited() < 0);
  network = 1;
  idle = 100;
  run_slowly(4000);
}
/* the clock set by hand or by the network */
static void test_clock_set(void) {
  zero();
  wall += 3; /* the network's little corrections */
  run(1);
  wall -= 3;
  run(1);
  assert(!libAsks && !addonAsks);
  wall += 7200;
  run(5);
  assert(libAsks == 1 && addonAsks == 1);
  wall -= 7200;
  run(30);
  assert(libAsks == 1 && addonAsks == 2 && !rebuilt); /* (one more for the addons: the hour is not known) */
}
static void test_window_left(void) {
  zero();
  focus(0);
  run(100);
  focus(1);
  run(1);
  assert(!addonAsks);
  focus(0);
  run(400);
  zero();
  focus(1);
  run(1);
  assert(libAsks == 1 && addonAsks == 1);
  run(70);
  SDL_Event e = { .type = SDL_APP_DIDENTERFOREGROUND }; /* a phone, a TV */
  zero();
  watch(NULL, &e);
  run(1);
  assert(libAsks == 1 && addonAsks == 1);
  watch(NULL, &e); /* and again at once: the library, not the addons */
  run(1);
  assert(libAsks == 2 && addonAsks == 1);
}
/* left open: the addons about every hour; the same list changes nothing, another one is taken in a pause */
static void test_hours(void) {
  run_slowly(3700);
  zero();
  run_slowly(3 * 3600);
  assert(addonAsks == 3 && !rebuilt && !invalidated && !addonsChanged && !told);
  zero();
  addonsNew = 1;
  run_slowly(3600);
  assert(addonAsks == 1 && addonsChanged == 1 && rebuilt == 1 && told == 1);
  /* never during a film: after it */
  zero();
  film = 1;
  run_slowly(3 * 3600);
  assert(!addonAsks);
  film = 0;
  run(2);
  assert(addonAsks == 1);
  /* nor with the remote in use */
  zero();
  idle = 0;
  run_slowly(2 * 3600);
  assert(!addonAsks);
  idle = 100;
  run(2);
  assert(addonAsks == 1);
}
/* the list changes with the remote moving: Home waits for a pause, 5 s at most */
static void test_quiet_rebuild(void) {
  run(100);
  zero();
  wall += 7200;
  idle = 0;
  addonsNew = 1;
  run(2);
  assert(addonsChanged == 1 && !rebuilt);
  idle = 1;
  run(0.5);
  assert(rebuilt == 1);
  idle = 100;
  /* on another page: nothing of it moves */
  zero();
  SCR = SCR_DETAIL;
  addonsNew = 1;
  wall += 7200;
  run(10);
  assert(addonsChanged == 1 && !rebuilt);
  SCR = SCR_HOME;
}
/* Home left on the screen: today's lists, once */
static void test_home_old(void) {
  run(300);
  zero();
  homeOld = 1;
  run(300);
  assert(rebuilt == 1);
}
/* over the end of SDL's 32 bits */
static void test_clock(void) {
  double wrap = 4294967.296, before = clock_now();
  assert(before < wrap && before - awake < 0.01 && awake - before < 0.01);
  awake = wrap - 1;
  assert(SDL_GetTicks() > 4000000000u);
  before = clock_now();
  awake = wrap + 1;
  assert(SDL_GetTicks() < 2000);
  double after = clock_now() - before;
  assert(after > 1.999 && after < 2.001);
  run(1); /* (taken for a sleep: harmless) */
  run_slowly(3700);
  zero();
  run_slowly(3600);
  assert(addonAsks == 1 && libAsks >= 14); /* the timers go on */
  ClockGap g = { 0 };
  assert(!clock_gap(&g, 1e9, 50)); /* the first call has nothing to compare with */
  assert(!clock_gap(&g, 1e9 + 59, 50) && clock_gap(&g, 1e9 + 200, 50) && !clock_gap(&g, 5, 51));
  assert(!clock_gap(&g, 6, 52) && clock_gap(&g, 7, 152));
}
int main(void) {
  test_start();
  test_sleep();
  test_no_network_yet();
  test_clock_set();
  test_window_left();
  test_hours();
  test_quiet_rebuild();
  test_home_old();
  test_clock();
  puts("awake: ok");
  return 0;
}

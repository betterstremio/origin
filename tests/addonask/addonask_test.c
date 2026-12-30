/* sync_addons_first: the account asked for its addons before a title without any goes on (core/sync.c itself; the rest
   of the app is a clock, an account that answers when told to, and a count of its stream addons). */
#include "core/app.h"
#include "core/iptv.h"
#include "core/nuvio.h"
#include "core/sync.h"
#include "screens/board.h"
#include "screens/player.h"
#include "platform/plat.h"
#include "ui/img.h"
#include <SDL2/SDL.h>
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

Scr SCR = SCR_DETAIL;
static double now = 100;
static int have, signedIn = 1, asked, toasts,
                 atOnce; /* have: the stream addons; atOnce: the answer comes inside the call */
static struct {
  void (*cb)(int, void *);
  void *ud;
} out[8];
double app_now(void) {
  return now;
}
int sb_signed_in(void) {
  return signedIn;
}
int sb_stream_addons(const char *type, const char *vid, StreamAddon *o, int max) {
  return have < max ? have : max;
}
int iptv_is_id(const char *id) {
  return !strncmp(id, "iptv:", 5);
}
void sb_sync_addons(void (*cb)(int, void *), void *ud) {
  assert(asked < 8);
  out[asked].cb = cb;
  out[asked++].ud = ud;
  if (atOnce)
    cb(0, ud);
}
static void answer(int i, int addons) { /* the account answers request i */
  int changed = addons != have;
  have = addons;
  out[i].cb(changed, out[i].ud);
}
void toast(const char *msg, int ms, const char *key) {
  toasts++;
}
/* the parts of sync.c this test does not reach, or that only have to be there */
const char *T(const char *en) {
  return en;
}
void SDL_AddEventWatch(SDL_EventFilter filter, void *ud) {}
int plat_lifecycle(const SDL_Event *e) {
  return 0;
}
int app_away(void) {
  return 0;
}
void app_away_set(int away) {}
float app_idle(void) {
  return 0;
}
void app_go(Scr s, const void *params, int replace) {}
int player_open(void) {
  return 1;
}
void board_invalidate(void) {}
void board_invalidate_all(void) {}
void board_addons_changed(void) {}
void board_rebuild(void) {}
void board_kinds_stale(void) {}
void img_background(void) {}
void sb_pull_library(void (*cb)(int, void *), void *ud) {}
unsigned sb_lib_sync_age(void) {
  return 0;
}
int acct_is_nuvio(void) {
  return 0;
}
int acct_restore_kept(void) {
  return 0;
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
int device_kids_active(void) {
  return 0;
}

static int listGo, playGo, lastUd;
static void list_go(void *ud) {
  listGo++;
  lastUd = (int)(intptr_t)ud;
}
static void play_go(void *ud) {
  playGo++;
}
static int list(int tok) {
  return sync_addons_first("movie", "tt1", list_go, (void *)(intptr_t)tok);
}
static void later(double s) {
  now += s;
  sync_tick();
}
int main(void) {
  sync_init();
  sync_tick();
  now += 5;
  sync_tick(); /* the start's own addon sync */
  asked = 0;
  /* nothing to wait for: an addon is there, a playlist's channel, nobody signed in */
  have = 1;
  assert(!list(1));
  have = 0;
  assert(!sync_addons_first("tv", "iptv:1", list_go, NULL));
  signedIn = 0;
  assert(!list(1));
  signedIn = 1;
  assert(!asked);
  /* one came in: it goes on once, from the tick, and nothing is asked again by itself */
  assert(list(2) && asked == 1 && !listGo);
  later(1);
  assert(!listGo);
  answer(0, 1);
  assert(!listGo && toasts == 1);
  later(0.1);
  assert(listGo == 1 && lastUd == 2);
  later(60);
  assert(listGo == 1 && asked == 1);
  /* still none: it goes on too, and the next press asks again */
  have = 0;
  assert(list(3) && asked == 2);
  answer(1, 0);
  later(0.1);
  assert(listGo == 2 && toasts == 1);
  assert(list(4) && asked == 3);
  /* pressed again while it is out: no second request, and only the last press goes on; the player waits beside it */
  assert(list(5) && sync_addons_first("movie", "tt2", play_go, NULL) && asked == 3);
  answer(2, 0);
  later(0.1);
  assert(listGo == 3 && lastUd == 5 && playGo == 1);
  /* no answer: it goes on by itself after a while, and a later press sends a new request */
  assert(list(6) && asked == 4);
  later(5);
  assert(listGo == 3);
  later(8);
  assert(listGo == 4 && lastUd == 6);
  assert(list(7) && asked == 5);
  /* the lost one fails now: the new one is still waited for */
  answer(3, 0);
  later(0.1);
  assert(listGo == 4);
  answer(4, 0);
  later(0.1);
  assert(listGo == 5);
  /* a late answer that does bring an addon ends the wait for the newer request */
  assert(list(8) && asked == 6);
  later(13);
  assert(listGo == 6 && list(9) && asked == 7);
  answer(5, 1);
  later(0.1);
  assert(listGo == 7 && lastUd == 9);
  /* an account that cannot be asked answers inside the call: still from the tick */
  have = 0;
  atOnce = 1;
  now += 20;
  assert(list(10) && listGo == 7);
  later(0.1);
  assert(listGo == 8 && lastUd == 10);
  puts("addons asked for before a title without any passed");
  return 0;
}

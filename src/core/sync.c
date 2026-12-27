#include "core/sync.h"
#include "core/stprof.h"
#include "core/kidslock.h"
#include "core/app.h"
#include "core/clock.h"
#include "core/i18n.h"
#include "core/nuvio.h"
#include "screens/board.h"
#include "screens/player.h"
#include "platform/plat.h"
#include "ui/img.h"
#include <SDL2/SDL.h>
#include <math.h>
#include <time.h>

static double bootAt, idleAt;
static int libBoot, addonBoot;
static volatile int resumed; /* set from SDL's event watch, read once a frame */
#define LEFT_S 300 /* a computer's window without the keyboard for this long was left: its viewer was elsewhere */
static volatile double unfocusedAt; /* (clock_now; 0: it has it) */
static volatile int purgeWanted; /* sent away on another thread: webOS lets pictures go after the grace period */
static double awayAt; /* when it left (main-thread time) */
#define PURGE_AFTER_S 10.0
static int rebuildWanted, homeSettingsWanted;
static double rebuildSince;

/* events are watched here, not taken: the frame loop still sees all of them */
static int SDLCALL on_event(void *ud, SDL_Event *e) {
  (void)ud;
  int l = plat_lifecycle(e);
  if (l > 0) {
    app_away_set(0);
    resumed = 1;
  } else if (l < 0) {
    if (!app_away()) { /* the app thread releases GL and media resources; event watches may run elsewhere */
      purgeWanted = 1;
      awayAt = app_now();
    }
    app_away_set(1);
  }
  if (e->type == SDL_WINDOWEVENT && e->window.event == SDL_WINDOWEVENT_FOCUS_LOST)
    unfocusedAt = clock_now();
  else if (e->type == SDL_WINDOWEVENT && e->window.event == SDL_WINDOWEVENT_FOCUS_GAINED) {
    if (unfocusedAt > 0 && clock_now() - unfocusedAt >= LEFT_S)
      resumed = 1;
    unfocusedAt = 0;
  }
  return 0;
}
/* a pull that changed the library: applied in a pause of the remote (a rebuild in the middle of a move is a
   hitch), at most 5 s later */
static void rebuild_soon(void) {
  board_invalidate();
  if (!rebuildWanted) {
    rebuildWanted = 1;
    rebuildSince = app_now();
  }
}
void sync_home_changed(void) {
  homeSettingsWanted = 1; /* (held while an addon sync is out: its rebuild covers this one) */
}
static void on_lib(int changed, void *ud) {
  (void)ud;
  if (!changed)
    return;
  player_library_came();
  rebuild_soon();
}
/* ---- the library after a while away: what is here may be old, and a place taken from it would be written over the
   newer one of another device. It is asked until the account has answered: a computer that wakes up has no network for
   its first seconds. ---- */
#define LIB_ASK_FOR 600 /* (then the check of every few minutes goes on) */
static int libWanted, libAsks;
static double libWantAt, libAskAt;
static void lib_want(void) {
  libWanted = 0;
  if (!sb_signed_in() || (!acct_is_nuvio() && sp_local_only())) /* (nobody to ask) */
    return;
  libWanted = 1;
  libWantAt = app_now();
  libAsks = 0;
  libAskAt = 0;
}
double sync_library_awaited(void) {
  return libWanted ? app_now() - libWantAt : -1;
}
static void lib_want_tick(double now) {
  if (!libWanted)
    return;
  if (sb_lib_answered() >= libWantAt) {
    libWanted = 0;
    if (board_home_old())
      rebuild_soon(); /* (now that the network is there) */
  } else if (now - libWantAt >= LIB_ASK_FOR || !sb_signed_in())
    libWanted = 0;
  else if (now >= libAskAt) {
    libAskAt = now + (libAsks < 5 ? 2 << libAsks : 60);
    libAsks++;
    sb_pull_library(on_lib, NULL); /* (one still out from before the sleep: nothing is sent, the next try does it) */
  }
}
/* ---- the addons: asked again when the app comes back and about every hour, never during a film; the answer changes
   nothing unless the list did ---- */
#define ADDONS_EVERY 3600
#define ADDONS_APART 60 /* (coming and going between two apps) */
static int addonsWanted;
static double addonsAt; /* time(): it goes on while a computer sleeps */
static void on_addons(int changed, void *ud);
static void addons_ask(void) {
  addonsWanted = 0;
  addonsAt = (double)time(NULL);
  sb_sync_addons(on_addons, NULL);
}
static double addons_age(void) { /* (either way: the clock may have been set back) */
  return fabs((double)time(NULL) - addonsAt);
}
static void addons_tick(void) {
  if (!addonBoot || player_open() || libWanted || !sb_signed_in()) /* (libWanted: is there a network?) */
    return;
  if (addonsWanted || (addons_age() >= ADDONS_EVERY && app_idle() > 5))
    addons_ask();
}
static void on_addons(int changed, void *ud) {
  (void)ud;
  if (changed <= 0)
    return;
  if (!player_open())
    toast(T("Addons updated"), 2600, NULL);
  board_addons_changed();
  homeSettingsWanted = 0;
  rebuild_soon(); /* (in a pause of the remote; it covers one that was waiting) */
}
void sync_addons_again(void) {
  addons_ask();
}
void sb_sync_soon(int force) {
  if (!libBoot)
    return; /* the pull a moment after start covers it */
  if (!force && sb_lib_sync_age() < 60000)
    return;
  sb_pull_library(on_lib, NULL);
}
void sync_after_switch(void) {
  libBoot = addonBoot = 1;
  addons_ask();
  lib_want();
}
void sync_init(void) {
  bootAt = idleAt = app_now();
  addonsAt = (double)time(NULL); /* (asked below, or by the sign-in) */
  if (!sb_signed_in())
    libBoot = addonBoot = 1; /* signing in fetches both itself */
  SDL_AddEventWatch(on_event, NULL);
}
void sync_tick(void) {
  double now = app_now();
  if (acct_is_nuvio()) {
    nv_tick(); /* (a Stremio account never comes here) */
    static int gone;
    if (nv_session_lost() && !gone && SCR != SCR_LOGIN && !player_open() && !device_kids_active()) {
      gone = 1; /* the server ended the session: sign in again, said, not a silent empty app */
      nv_logout();
      board_invalidate_all();
      toast(T("Your Nuvio session ended. Sign in again"), 4000, NULL);
      if (acct_restore_kept()) {
        board_invalidate_all(); /* (the kept account's own tabs and rows) */
        app_go(SCR_HOME, NULL, 1);
        sync_after_switch();
      } else
        app_go(SCR_LOGIN, NULL, 1);
    }
    if (!nv_session_lost())
      gone = 0;
  }
  if (!libBoot && now - bootAt >= 0.7) {
    libBoot = 1;
    lib_want();
  }
  if (!addonBoot && now - bootAt >= 0.9) {
    addonBoot = 1;
    addons_ask();
  }
  if (purgeWanted && (!app_away() || app_now() - awayAt >= PURGE_AFTER_S)) {
    purgeWanted = 0;
    if (app_away()) /* (not when it is back already: that would empty the screen it just came back to) */
      img_background();
  }
  static ClockGap ticks;
  if (clock_gap(&ticks, (double)time(NULL), now) || resumed) {
    resumed = 0;
    if (libBoot)
      lib_want();
    addonsWanted |= addons_age() >= ADDONS_APART;
  } /* back from another app, relaunched, or the computer slept */
  lib_want_tick(now);
  addons_tick();
  if (now - idleAt >= 240) {
    idleAt = now;
    if (!app_away() && app_idle() > 20 && sb_signed_in()) {
      sb_sync_soon(0);
      if (SCR == SCR_HOME && !libWanted && !player_open() && board_home_old())
        rebuild_soon(); /* (left on Home: today's lists are there when somebody comes back) */
    }
  }
  if (homeSettingsWanted && !nv_addons_pending()) {
    homeSettingsWanted = 0;
    board_kinds_stale(); /* (the Shows and Movies rows leave out Home's: they follow it) */
    rebuild_soon();
  }
  if (rebuildWanted && (app_idle() >= 0.7 || now - rebuildSince >= 5)) {
    rebuildWanted = 0;
    if ((SCR == SCR_HOME || SCR == SCR_LIB) && !player_open())
      board_rebuild(); /* elsewhere: rebuilt when shown */
  }
}
void sync_away_tick(void) {
#if SB_WEBOS
  if (purgeWanted && app_away() && app_now() - awayAt >= PURGE_AFTER_S) {
    purgeWanted = 0;
    img_background();
  }
#endif
}

/* What the long press on the app's icon lists for each kind of account, and what a tap opens (core/shortcuts.c). */
#include "core/app.h"
#include "core/i18n.h"
#include "core/prof.h"
#include "core/shortcuts.h"
#include "core/stremio.h"
#include "platform/plat.h"
#include "screens/player.h"
#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int in = 1, kids, nuvio, profs, pin, cur, asking, gen, touch = 1, naming = 1;
static const char *cw[2], *playing;
static char listed[1200], did[200];
static Uint32 ms = 5;
Uint32 SDL_GetTicks(void) {
  return ms;
}
void SDL_AtomicLock(SDL_SpinLock *l) {
  (void)l;
}
void SDL_AtomicUnlock(SDL_SpinLock *l) {
  (void)l;
}
Scr SCR = SCR_HOME;
Screen *app_overlay;
int app_splash_done = 1;
const char *store_get(const char *k, const char *def) {
  return !strcmp(k, "iconTitle") && naming ? "true" : def;
}
int form_touch(void) {
  return touch;
}
int sb_signed_in(void) {
  return in;
}
int kids_active(void) {
  return kids;
}
int acct_is_nuvio(void) {
  return nuvio;
}
int prof_count(void) {
  return profs;
}
int prof_current(void) {
  return cur;
}
int prof_get(int i, NvProfile *p) {
  memset(p, 0, sizeof *p);
  p->pin = pin;
  return i < profs;
}
int profiles_is_open(void) {
  return asking;
}
unsigned lib_version(void) {
  return (unsigned)gen;
}
unsigned app_cw_version(void) {
  return 0;
}
unsigned i18n_gen(void) {
  return 1;
}
const char *T(const char *s) {
  return s;
}
int lib_cw_items(ItemList *l) {
  l->items = calloc(2, sizeof *l->items);
  for (l->n = 0; l->n < 2 && cw[l->n]; l->n++) {
    snprintf(l->items[l->n].id, sizeof l->items->id, "%s", cw[l->n]);
    snprintf(l->items[l->n].name, sizeof l->items->name, "Name\tof\n%s", cw[l->n]);
  }
  return l->n;
}
void itemlist_clear(ItemList *l) {
  free(l->items);
}
void plat_shortcuts(const char *l) {
  snprintf(listed, sizeof listed, "%s", l);
}
int player_open(void) {
  return playing != NULL;
}
int player_is(const char *id) {
  return playing && !strcmp(playing, id);
}
void player_close(void) {
  strcat(did, "close ");
}
void player_cast(int cmd, double pos) {
  strcat(did, cmd == 2 && pos == 0 ? "play " : "? ");
}
void phone_go_tab(int s) {
  strcat(did, s == SCR_HOME ? "home " : s == SCR_SEARCH ? "search " : s == SCR_LIB ? "library " : "? ");
}
void app_open_item(const Item *it) {
  strcat(strcat(did, it->id), " ");
}

static int bad;
static void is(const char *what, const char *got, const char *want) {
  if (strcmp(got, want)) {
    printf("FAILED: %s\n got: %s\nwant: %s\n", what, got, want);
    bad++;
  }
}
#define TWO "search\tSearch\nlibrary\tMy List\n"
static void list(const char *what, const char *want) {
  gen++;
  ms += 1010; /* (it looks once a second) */
  shortcuts_tick();
  is(what, listed, want);
}
static void tap(const char *w, const char *want) {
  did[0] = 0;
  shortcuts_open(w);
  shortcuts_tick();
  is(w, did, want);
  did[0] = 0;
  shortcuts_tick();
  is("once", did, "");
}
int main(void) {
  cw[0] = "tt1";
  cw[1] = "kitsu:2:3";
  touch = 0;
  shortcuts_tick();
  is("a TV", listed, "");
  touch = 1;
  list("one viewer", TWO "continue/tt1\tName of tt1\n");
  naming = 0;
  list("not asked for: no title", TWO "continue\tContinue Watching\n");
  naming = 1;
  cw[0] = "tt7";
  gen++;
  shortcuts_away();
  is("left with another film: at once", listed, TWO "continue/tt7\tName of tt7\n");
  cw[0] = "tt1";
  profs = 1;
  list("one profile", TWO "continue/tt1\tName of tt1\n");
  pin = 1;
  list("a profile with a PIN", TWO "continue\tContinue Watching\n");
  pin = 0;
  profs = 2;
  list("two profiles", TWO "continue\tContinue Watching\n");
  profs = 0;
  nuvio = 1;
  list("profiles not in yet", TWO "continue\tContinue Watching\n");
  nuvio = 0;
  kids = 1;
  list("Kids mode", "-\tContinue Watching\n");
  tap("search", "");
  tap("continue/tt1", "");
  kids = in = 0;
  list("signed out", "-\tContinue Watching\n");
  tap("continue", "");
  in = 1;

  tap("search", "search ");
  tap("library", "library ");
  tap("continue", "home tt1 ");
  tap("continue/kitsu:2:3", "home kitsu:2:3 ");
  tap("continue/tt9", ""); /* another profile's */
  asking = 1;
  tap("continue/tt1", ""); /* who is watching, or the PIN: it waits */
  cw[0] = "tt5", cw[1] = NULL;
  asking = 0;
  shortcuts_tick();
  is("another profile chosen", did, "");
  cw[0] = "tt1";
  playing = "tt1";
  tap("continue/tt1", "play ");
  cw[1] = "tt2";
  shortcuts_open("continue/tt2");
  shortcuts_tick();
  shortcuts_tick();
  is("a film open: closed once", did, "close ");
  playing = NULL;
  shortcuts_tick();
  is("then the title", did, "close home tt2 ");
  cw[0] = NULL;
  list("nothing begun", TWO "-\tContinue Watching\n");
  if (bad)
    return 1;
  puts("shortcuts: ok");
  return 0;
}

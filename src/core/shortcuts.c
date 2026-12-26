#include "core/shortcuts.h"
#if SB_SHORTCUTS
#include "core/app.h"
#include "core/form.h"
#include "core/i18n.h"
#include "core/keys.h"
#include "core/prof.h"
#include "core/store.h"
#include "core/stremio.h"
#include "platform/plat.h"
#include "screens/phone.h"
#include "screens/player.h"
#include "screens/profiles.h"
#include <SDL2/SDL.h>
#include <stdio.h>
#include <string.h>

static SDL_SpinLock lock;
static char tapped[96];
void shortcuts_open(const char *what) {
  if (!what || strlen(what) >= sizeof tapped)
    return;
  SDL_AtomicLock(&lock);
  snprintf(tapped, sizeof tapped, "%s", what);
  SDL_AtomicUnlock(&lock);
}
/* the title may be named: the user said so (Settings > Appearance, off by default), and the account is one person's,
   open to whoever holds the phone */
static int may_name(void) {
  NvProfile p;
  int n = prof_count();
  if (strcmp(store_get("iconTitle", "false"), "true"))
    return 0;
  if (n == 0)
    return !acct_is_nuvio(); /* (a Nuvio account always has profiles: theirs are not in yet) */
  return n == 1 && prof_get(0, &p) && !p.pin;
}
/* the list, a line each: what, a tab, its name. "-" names Continue Watching while it is not offered (one the user put
   on the home screen stays there, and must not keep an old title) */
static void list_make(char *out, size_t cap) {
  ItemList cw = { 0 };
  int in = sb_signed_in() && !kids_active(), n = 0;
  if (in)
    n = snprintf(out, cap, "search\t%s\nlibrary\t%s\n", T("Search"), T("My List"));
  if (in)
    lib_cw_items(&cw);
  if (cw.n > 0 && may_name()) {
    char name[sizeof cw.items->name];
    snprintf(name, sizeof name, "%s", cw.items[0].name);
    for (char *c = name; *c; c++)
      if ((unsigned char)*c < ' ')
        *c = ' ';
    snprintf(out + n, cap - (size_t)n, "continue/%s\t%s\n", cw.items[0].id, name);
  } else
    snprintf(out + n, cap - (size_t)n, "%s\t%s\n", cw.n > 0 ? "continue" : "-", T("Continue Watching"));
  itemlist_clear(&cw);
}
static void list_tick(int now_too) {
  static Uint32 at;
  static char told[1200];
  static struct {
    unsigned lib, next, lang;
    int prof, count, open;
  } was;
  Uint32 now = SDL_GetTicks();
  if (at && now - at < 1000 && !now_too)
    return;
  at = now | 1;
  int open = sb_signed_in() | kids_active() << 1 | may_name() << 2;
  if (*told && was.lib == lib_version() && was.next == app_cw_version() && was.lang == i18n_gen() &&
      was.prof == prof_current() && was.count == prof_count() && was.open == open)
    return;
  was.lib = lib_version();
  was.next = app_cw_version(); /* (before the list is made: making it can ask for another pass) */
  was.lang = i18n_gen();
  was.prof = prof_current();
  was.count = prof_count();
  was.open = open;
  char l[sizeof told];
  list_make(l, sizeof l);
  if (!strcmp(l, told))
    return;
  snprintf(told, sizeof told, "%s", l);
  plat_shortcuts(told);
}
/* what Continue Watching of the profile in use has under that id, or its first (id ""); 0 when it has none: a title
   that another profile left on the icon is not opened */
static int cw_find(const char *id, Item *out) {
  ItemList cw = { 0 };
  int found = 0;
  lib_cw_items(&cw);
  for (int i = 0; i < cw.n && !found; i++)
    if (!*id || !strcmp(cw.items[i].id, id)) {
      *out = cw.items[i];
      found = 1;
    }
  itemlist_clear(&cw);
  return found;
}
static void open_tick(void) {
  char w[sizeof tapped];
  SDL_AtomicLock(&lock);
  snprintf(w, sizeof w, "%s", tapped);
  SDL_AtomicUnlock(&lock);
  if (!*w || !app_splash_done || profiles_is_open())
    return; /* (who is watching comes first, and the PIN) */
  static char closing[sizeof tapped]; /* the film that was open is on its way out for this one */
  static Item it;
  if (sb_signed_in() && SCR != SCR_LOGIN && !kids_active()) {
    int cont = !strncmp(w, "continue", 8);
    if (cont && strcmp(closing, w) && !cw_find(w[8] == '/' ? w + 9 : "", &it))
      fprintf(stderr, "[shortcut] nothing to continue\n");
    else if (cont && player_is(it.id))
      player_cast(2, 0); /* the film itself, left paused */
    else if (player_open()) {
      if (strcmp(closing, w))
        player_close();
      snprintf(closing, sizeof closing, "%s", w);
      return; /* (the title stays as found: closing saves the film's place, which changes the order) */
    } else {
      fprintf(stderr, "[shortcut] %.8s\n", w);
      if (app_overlay) {
        app_overlay->key(K_BACK);
        app_overlay = NULL;
      }
      phone_go_tab(cont ? SCR_HOME : !strcmp(w, "search") ? SCR_SEARCH : SCR_LIB);
      if (cont)
        app_open_item(&it); /* (Home is under it) */
    }
  }
  closing[0] = 0;
  SDL_AtomicLock(&lock);
  if (!strcmp(tapped, w))
    tapped[0] = 0;
  SDL_AtomicUnlock(&lock);
}
void shortcuts_tick(void) {
  if (!form_touch())
    return;
  open_tick();
  list_tick(0);
}
void shortcuts_away(void) {
  if (form_touch() && app_splash_done)
    list_tick(1);
}
#endif

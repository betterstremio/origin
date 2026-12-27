#include "core/epnotes.h"
#if SB_EP_NOTES
#include "core/app.h"
#include "core/form.h"
#include "core/i18n.h"
#include "core/prof.h"
#include "core/store.h"
#include "core/stremio.h"
#include "platform/plat.h"
#include "screens/profiles.h"
#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int again = 1; /* said again although it is the same: after a start (a forced stop makes Android forget it), and
                         once the viewer has allowed the notices */
static int waiting; /* the system is asking the viewer whether notices are allowed */
static int on(void) {
  return !strcmp(store_get("epNotes", "false"), "true");
}
#define KEPT "epNotesTold" /* the list as the system has it: also what is known at the next start, before any answer \
                            */
#define WHOSE "epNotesOf" /* the profile that list is of */
typedef struct {
  time_t at;
  char id[64], name[256], say[200];
} Note;
static int cmp_note(const void *a, const void *b) {
  const Note *x = a, *y = b;
  return x->at < y->at ? -1 : x->at > y->at;
}
static int plain(const char *id) { /* an id that can stand in a link as it is */
  return *id && !id[strspn(id, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789:._-")];
}
static void one_line(char *s) {
  for (; *s; s++)
    if ((unsigned char)*s < ' ')
      *s = ' ';
}
/* the list the system has is another profile's, one that is still there */
static int others(void) {
  NvProfile p;
  int whose = atoi(store_get(WHOSE, "-1"));
  if (whose < 0 || whose == prof_current())
    return 0;
  for (int i = 0; i < prof_count(); i++)
    if (prof_get(i, &p) && p.index == whose)
      return 1;
  return !prof_count(); /* (the profiles are not read yet) */
}
/* what the system was told of this title already, when it is still to come */
static int told_before(const char *list, const char *id, time_t now, Note *n) {
  size_t k = strlen(id);
  for (const char *p = strchr(list, '\n'); p && p[1]; p = strchr(p, '\n')) {
    long long at = 0;
    if (!strncmp(++p, id, k) && p[k] == '\t' &&
        sscanf(p + k + 1, "%lld\t%255[^\t\n]\t%199[^\t\n]", &at, n->name, n->say) == 3)
      return (n->at = (time_t)at) > now;
  }
  return 0;
}
/* the kind of notice's name (Android's own settings list it), then a line each: the id, a tab, the time, a tab, the
   title, a tab, what is said of it. was: the list before this one. A series whose episodes are not read yet, as just
   after the start or without a network, stays as it was there; so does an episode that is out and not watched, until
   its notice was due */
static void list_make(char *out, size_t cap, const char *was) {
  Note *l = NULL;
  ItemList cw = { 0 };
  time_t now = time(NULL);
  int n = 0, at;
  *out = 0;
  if (!sb_signed_in())
    return;
  if (!on() || kids_active()) { /* the phone is somebody else's too: whose list it is still gets its notices */
    if (others())
      snprintf(out, cap, "%s", was);
    return;
  }
  lib_cw_items_k(&cw, LIB_CW_SOON);
  if (cw.n > 0)
    l = malloc(sizeof *l * (size_t)cw.n);
  for (int i = 0; l && i < cw.n; i++) {
    const Item *it = &cw.items[i];
    char se[12], ep[12], say[sizeof l->say];
    if (!plain(it->id))
      continue;
    snprintf(l[n].id, sizeof l[n].id, "%s", it->id);
    snprintf(se, sizeof se, "%d", it->upSe);
    snprintf(ep, sizeof ep, "%d", it->upEp);
    snprintf(say, sizeof say, "%s",
             it->upSe > 0 && it->upEp > 0 ? T1("{e} is out", "e", T2("S{s}E{e}", "s", se, "e", ep))
                                          : T("A new episode is out"));
    if (it->airsAt <= 0) { /* (one that came out at night, its notice still waits for the morning) */
      n += told_before(was, it->id, now, &l[n]) && (!it->airsAt || !strcmp(l[n].say, say));
      continue;
    }
    if ((l[n].at = epnote_when((time_t)it->airsAt)) <= now)
      continue;
    snprintf(l[n].name, sizeof l[n].name, "%s", it->name);
    one_line(l[n].name);
    memcpy(l[n].say, say, sizeof say);
    n++;
  }
  itemlist_clear(&cw);
  if (n)
    qsort(l, (size_t)n, sizeof *l, cmp_note);
  at = n ? snprintf(out, cap, "%s\n", T("New episodes")) : 0;
  for (int i = 0; i < n && i < EP_NOTES_MAX && at < (int)cap; i++) {
    int k =
        snprintf(out + at, cap - (size_t)at, "%s\t%lld\t%s\t%s\n", l[i].id, (long long)l[i].at, l[i].name, l[i].say);
    if (k >= (int)cap - at) {
      out[at] = 0; /* (no half line) */
      break;
    }
    at += k;
  }
  free(l);
}
static void list_tick(int now_too) {
  static Uint32 at;
  static int made; /* a look was taken since the start */
  if (waiting)
    return; /* (the system takes no notice before the viewer allowed them) */
  static char told[EP_NOTES_MAX * 560];
  static struct {
    unsigned lib, next, lang;
    int prof, open;
    time_t day;
  } was;
  Uint32 now = SDL_GetTicks();
  if (at && now - at < 3000 && !now_too)
    return;
  at = now | 1;
  int open = on() | sb_signed_in() << 1 | kids_active() << 2;
  time_t day = time(NULL) / 21600; /* (an app left open: another episode comes within the two weeks) */
  if (made && was.lib == lib_version() && was.next == app_cw_version() && was.lang == i18n_gen() &&
      was.prof == prof_current() && was.open == open && was.day == day)
    return;
  was.lib = lib_version();
  was.next = app_cw_version(); /* (before the list is made: making it can ask for another pass) */
  was.lang = i18n_gen();
  was.prof = prof_current();
  was.open = open;
  was.day = day;
  static char l[sizeof told];
  if (!made)
    snprintf(told, sizeof told, "%s", store_get(KEPT, ""));
  made = 1;
  list_make(l, sizeof l, told);
  if (on() && !kids_active() && sb_signed_in()) {
    char me[16];
    snprintf(me, sizeof me, "%d", prof_current());
    if (strcmp(store_get(WHOSE, ""), me))
      store_set(WHOSE, me);
  }
  int same = !strcmp(l, told);
  if (same && (!again || !*l))
    return;
  again = 0;
  if (!same) {
    memcpy(told, l, sizeof told);
    store_set(KEPT, *told ? told : NULL);
  }
  plat_ep_notes(told);
}
void epnotes_switched(void) {
  waiting = on();
  if (waiting)
    plat_ep_notes_ask();
}
void epnotes_tick(void) {
  if (!form_touch() || !app_splash_done)
    return;
  int ok = waiting ? plat_ep_notes_ok() : -1;
  if (ok >= 0) {
    waiting = 0;
    again = 1;
  }
  if (!ok) { /* refused, now or before: the switch says so */
    store_set("epNotes", "false");
    toast(T("Allow notifications for Origin in the phone’s settings first"), 5000, NULL);
  }
  list_tick(0);
}
void epnotes_away(void) {
  if (form_touch() && app_splash_done)
    list_tick(1);
}
#endif

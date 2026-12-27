/* which new episodes the phone is told to say, when, and when it is told again */
#include "core/app.h"
#include "core/epnotes.h"
#include "core/form.h"
#include "core/i18n.h"
#include "core/prof.h"
#include "core/stremio.h"
#include "platform/plat.h"
#include "screens/profiles.h"
#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int app_splash_done = 1;
static int touch = 1, signedIn = 1, kids, answer = -1, asked, sent, toasts;
static unsigned lib = 1, next = 1;
static char sw[8] = "true", kept[16384], got[16384], whose[16];
static int prof = 1, profs = 2;
static Uint32 ms = 5000;
static Item row[24];
static int rows;

Uint32 SDL_GetTicks(void) {
  return ms;
}
const char *store_get(const char *k, const char *d) {
  if (!strcmp(k, "epNotes"))
    return *sw ? sw : d;
  if (!strcmp(k, "epNotesOf"))
    return *whose ? whose : d;
  return !strcmp(k, "epNotesTold") && *kept ? kept : d;
}
void store_set(const char *k, const char *v) {
  if (!strcmp(k, "epNotes"))
    snprintf(sw, sizeof sw, "%s", v);
  else if (!strcmp(k, "epNotesOf"))
    snprintf(whose, sizeof whose, "%s", v ? v : "");
  else if (!strcmp(k, "epNotesTold"))
    snprintf(kept, sizeof kept, "%s", v ? v : "");
}
int form_touch(void) {
  return touch;
}
int prof_current(void) {
  return prof;
}
int prof_count(void) {
  return profs;
}
int prof_get(int i, NvProfile *p) {
  memset(p, 0, sizeof *p);
  p->index = i + 1;
  return i < profs;
}
int kids_active(void) {
  return kids;
}
int sb_signed_in(void) {
  return signedIn;
}
unsigned lib_version(void) {
  return lib;
}
unsigned app_cw_version(void) {
  return next;
}
unsigned i18n_gen(void) {
  return 1;
}
const char *T(const char *s) {
  return s;
}
const char *T1(const char *s, const char *k, const char *v) {
  static char b[64];
  (void)k;
  snprintf(b, sizeof b, "%s%s", v, strchr(s, '}') + 1);
  return b;
}
const char *T2(const char *s, const char *k, const char *v, const char *l, const char *w) {
  static char b[32];
  (void)s, (void)k, (void)l;
  snprintf(b, sizeof b, "S%sE%s", v, w);
  return b;
}
void toast(const char *s, int t, const char *i) {
  (void)s, (void)t, (void)i;
  toasts++;
}
int lib_cw_items_k(ItemList *l, int kind) {
  if (kind != LIB_CW_SOON)
    abort();
  l->items = malloc(sizeof row);
  memcpy(l->items, row, sizeof row);
  return l->n = rows;
}
void itemlist_clear(ItemList *l) {
  free(l->items);
  memset(l, 0, sizeof *l);
}
void plat_ep_notes(const char *l) {
  snprintf(got, sizeof got, "%s", l);
  sent++;
}
void plat_ep_notes_ask(void) {
  asked++;
}
int plat_ep_notes_ok(void) {
  return answer;
}

static int bad;
static void ok(const char *what, int yes) {
  if (!yes) {
    printf("FAILED: %s\n%s\n", what, got);
    bad++;
  }
}
static void put(const char *id, const char *name, time_t airs) {
  Item *it = &row[rows++];
  memset(it, 0, sizeof *it);
  snprintf(it->id, sizeof it->id, "%s", id);
  snprintf(it->name, sizeof it->name, "%s", name);
  it->airsAt = airs;
  it->upSe = 2;
  it->upEp = 5;
}
static void look(void) {
  lib++;
  ms += 3100;
  epnotes_tick();
}
static time_t local(int day, int h, int m) {
  struct tm t = { .tm_year = 126, .tm_mon = 5, .tm_mday = day, .tm_hour = h, .tm_min = m, .tm_isdst = -1 };
  return mktime(&t);
}
int main(void) {
  /* by day, and a date alone in the morning of that day, wherever the phone is */
  static const char *const zones[] = { "UTC", "Europe/Madrid", "America/Los_Angeles", "Pacific/Auckland" };
  for (int i = 0; i < 4; i++) {
    setenv("TZ", zones[i], 1);
    tzset();
    ok("in the evening", epnote_when(local(10, 21, 30)) == local(10, 21, 30));
    ok("at night: that morning", epnote_when(local(10, 3, 1)) == local(10, 8, 0));
    ok("late: the next morning", epnote_when(local(30, 23, 5)) == local(31, 8, 0));
    ok("a date alone", epnote_when(1781049600) == local(10, 9, 0)); /* 2026-06-10 */
  }
  setenv("TZ", "UTC", 1);
  tzset();
  time_t noon = time(NULL) / 86400 * 86400 + 12 * 3600 + 60, d = 86400;
  char want[256];

  /* nearest first; an id that cannot stand in a link is left out; no tab or line break from a title */
  put("tt2", "Two\tof\nit", noon + 3 * d);
  put("tt1", "One", noon + 2 * d);
  put("a b/../c", "Bad", noon + 2 * d);
  put("tt3", "Not read yet", 0);
  look();
  snprintf(want, sizeof want, "New episodes\ntt1\t%lld\tOne\tS2E5 is out\ntt2\t%lld\tTwo of it\tS2E5 is out\n",
           (long long)(noon + 2 * d), (long long)(noon + 3 * d));
  ok("the list", !strcmp(got, want) && !strcmp(kept, want) && sent == 1);
  look();
  ok("the same list is not told twice", sent == 1);

  /* its episodes are out of reach: what the phone has of it stays */
  rows = 0;
  put("tt1", "One", 0);
  put("tt2", "Two of it", noon + 4 * d);
  look();
  snprintf(want, sizeof want, "New episodes\ntt1\t%lld\tOne\tS2E5 is out\ntt2\t%lld\tTwo of it\tS2E5 is out\n",
           (long long)(noon + 2 * d), (long long)(noon + 4 * d));
  ok("not read yet: as it was", !strcmp(got, want) && sent == 2);
  rows = 1;
  look();
  ok("a series gone from the list", !strstr(got, "tt2") && strstr(got, "tt1") && sent == 3);

  /* out since last night and not watched: its notice still comes in the morning. Watched, or another episode: gone */
  rows = 0;
  put("tt1", "One", -1);
  look();
  ok("out, its notice still to come", strstr(got, "tt1\t") && strstr(got, "\tS2E5 is out\n"));
  row[0].upEp = 6;
  look();
  ok("out, but another episode", !*got);

  /* no more than the phone is given, the nearest */
  rows = 0;
  for (int i = 0; i < 20; i++) {
    char id[16];
    snprintf(id, sizeof id, "tt%d", 100 + i);
    put(id, "Name", noon + (20 - i) * d);
  }
  look();
  int lines = 0;
  for (char *p = got; (p = strchr(p, '\n')); p++)
    lines++;
  ok("sixteen at most", lines == 1 + EP_NOTES_MAX && strstr(got, "tt119\t") && !strstr(got, "tt100\t"));

  /* another profile, a child's or one with the switch off, takes nothing from the one whose list it is */
  char hers[sizeof got];
  strcpy(hers, got);
  rows = 0;
  prof = 2;
  kids = 1;
  look();
  ok("Kids: the other profile's stays", *got && !strcmp(got, hers) && !strcmp(kept, hers));
  kids = 0;
  strcpy(sw, "false");
  look();
  ok("switched off here: the other profile's stays", !strcmp(got, hers));
  profs = 0;
  look();
  ok("the profiles are not read yet", !strcmp(got, hers));
  put("tt7", "His", noon + d);
  strcpy(sw, "true");
  profs = 2;
  look();
  ok("switched on here: this profile's", strstr(got, "tt7\t") && !strstr(got, "tt119\t"));
  prof = 1;
  look();
  prof = 3;
  profs = 3;
  strcpy(sw, "false");
  look();
  ok("a third one", *got);
  strcpy(whose, "4");
  look();
  ok("its profile is gone", !*got);
  prof = 1;
  strcpy(sw, "true");
  look();
  kids = 1;
  look();
  ok("its own profile is a child's now", !*got && !*kept);
  kids = 0;
  look();
  ok("back", *got);
  signedIn = 0;
  look();
  ok("signed out", !*got);
  signedIn = 1;
  look();
  strcpy(sw, "false");
  epnotes_switched();
  look();
  ok("switched off", !*got && !asked);

  /* on: the system asks; a no turns the switch back */
  strcpy(sw, "true");
  sent = 0;
  epnotes_switched();
  look();
  ok("asked, no answer yet: the phone is told nothing", asked == 1 && !toasts && !strcmp(sw, "true") && !sent);
  answer = 1;
  look();
  ok("allowed: told", sent == 1 && *got);
  epnotes_switched();
  look();
  ok("asked again and allowed: told once more, though it is the same", sent == 2);
  look();
  ok("and only once", sent == 2);
  answer = 0;
  look();
  ok("allowed", !toasts && !strcmp(sw, "true") && *got);
  epnotes_switched();
  look();
  ok("refused", toasts == 1 && !strcmp(sw, "false") && !*got);

  /* a TV shows no such notices */
  strcpy(sw, "true");
  touch = 0;
  sent = 0;
  look();
  epnotes_away();
  ok("a TV", !sent);
  if (!bad)
    puts("epnotes: ok");
  return bad != 0;
}

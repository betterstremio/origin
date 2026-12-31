/* A Stremio account's profiles on this device (core/stprof.c) over the real store: the list, each profile's own data
   swapped in and back byte for byte, the account's own profile kept, the PIN, removing, and signing out. */
#include "core/stprof.h"
#include "core/kids.h"
#include "core/kidslock.h"
#include "core/prof.h"
#include "core/store.h"
#include "core/json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
void plat_thread_background(int nice) {
  (void)nice;
}

void nv_scope(int index, char *out, size_t cap) {
  snprintf(out, cap, "nv-%s-p%d", store_get("nvOwner", ""), index);
}

/* the profile layer (core/prof.c) as the account kinds define it, without the Nuvio client behind it */
int prof_local(void) {
  return strcmp(store_get("acctKind", ""), "nuvio") != 0;
}
int prof_current(void) {
  return prof_local() ? sp_current() : atoi(store_get("nvProfile", "0"));
}
int prof_scope(char *out, size_t cap) {
  int cur = prof_current();
  out[0] = 0;
  if (!cur)
    return 0;
  if (prof_local())
    sp_scope(cur, out, cap);
  else
    nv_scope(cur, out, cap);
  return 1;
}

static int fails, checks;
#define CHECK(c, what)                               \
  do {                                               \
    checks++;                                        \
    if (!(c)) {                                      \
      fails++;                                       \
      printf("FAIL %s (line %d)\n", what, __LINE__); \
    }                                                \
  } while (0)
static int has_file(const char *dir, const char *name) {
  char p[1300];
  struct stat st;
  snprintf(p, sizeof p, "%s/acct/%s.json", dir, name);
  return stat(p, &st) == 0;
}
static void put_lib(const char *id, const char *name) {
  char j[160];
  snprintf(j, sizeof j, "{\"%s\":{\"_id\":\"%s\",\"name\":\"%s\"}}", id, id, name);
  store_set_node("lib", cJSON_Parse(j));
}
/* "kidsProfiles" with one number changed, as if the time had passed */
static void set_kept(const char *k, double v) {
  cJSON *o = cJSON_Duplicate(store_node("kidsProfiles"), 1);
  cJSON_DeleteItemFromObject(o, k);
  cJSON_AddNumberToObject(o, k, v);
  store_set_node("kidsProfiles", o);
}
static const cJSON *mark(const char *scope) {
  return cJSON_GetObjectItem(js_obj(store_node("kidsProfiles"), "marks"), scope);
}
static void household(int current) {
  char n[8];
  snprintf(n, sizeof n, "%d", current);
  store_set("acctKind", "nuvio");
  store_set("nvOwner", "household");
  store_set("nvProfile", n);
  store_set_node("nvProfiles", cJSON_Parse("[{\"i\":1,\"pin\":true},{\"i\":2,\"name\":\"Mia\",\"pin\":false}]"));
}
/* the lock 3.3.15 kept: profile 2 of the household, age 7, PIN 1234 */
static cJSON *old_lock(int misses, long waitUntil) {
  char h[24];
  cJSON *o = cJSON_CreateObject();
  sp_pin_digest("kids-nv-household-p2", "1234", h, sizeof h);
  cJSON_AddStringToObject(o, "scope", "kids-nv-household-p2");
  cJSON_AddStringToObject(o, "pin", h);
  cJSON_AddNumberToObject(o, "profile", 2);
  cJSON_AddNumberToObject(o, "kidsAge", 7);
  cJSON_AddNumberToObject(o, "kidsLive", 0);
  if (misses) {
    cJSON_AddNumberToObject(o, "misses", misses);
    cJSON_AddNumberToObject(o, "waitUntil", (double)waitUntil);
  }
  return o;
}
int main(int argc, char **argv) {
  if (argc < 2)
    return 2;
  const char *dir = argv[1];
  store_init(dir);
  if (argc > 2) {
    if (!strcmp(argv[2], "nv-mark")) {
      household(2);
      CHECK(!device_kids_active() && device_kids_limit() < 0, "a name never makes a Kids profile");
      CHECK(device_kids_start(1, 7, 0, "1234") == 0, "not a profile that is not in use");
      CHECK(device_kids_start(2, 7, 0, "12") == 0 && device_kids_start(2, 7, 0, "123a") == 0 &&
                device_kids_start(2, 7, 0, "123456789") == 0 && device_kids_start(2, 7, 0, "") == 0,
            "a PIN that is not one");
      CHECK(device_kids_start(2, 18, 0, "1234") == 0 && device_kids_start(2, -1, 0, "1234") == 0,
            "an age that is not one");
      CHECK(device_kids_start(2, 7, 0, "1234") == 1, "marked");
      CHECK(device_kids_active() && device_kids_limit() == 7 && !device_kids_live(), "and restricted at once");
      CHECK(device_kids_start(2, 16, 1, "2222") == 0, "a mark is not written over");
      CHECK(!device_kids_pin_ok("0000") && device_kids_pin_ok("1234"), "the PIN is checked on the device");
      CHECK(device_kids_marked(2) && !device_kids_marked(1) && !device_kids_marked(0), "the chooser knows which one");
      CHECK(!js_bool(cJSON_GetArrayItem(store_node("nvProfiles"), 1), "pin", 1), "the account's own PIN is untouched");
      char *kept = cJSON_PrintUnformatted(store_node("kidsProfiles"));
      CHECK(kept && !strstr(kept, "1234"), "the PIN itself is not kept");
      free(kept);
      /* (no store_flush here: it is on disk when start returns, which the next phase reads) */
    } else if (!strcmp(argv[2], "nv-hold")) {
      CHECK(device_kids_active() && device_kids_limit() == 7 && !device_kids_live(), "a restart comes back restricted");
      store_set_node("nvProfiles", cJSON_CreateArray());
      store_remove("nvRefresh");
      CHECK(device_kids_limit() == 7, "a refresh without the profile, or a lost session, does not end it");
      store_set("nvProfile", "1");
      device_kids_sync();
      CHECK(device_kids_active() && device_kids_limit() == 7, "nor another profile put in its place without the PIN");
      household(2);
      CHECK(device_kids_set(17, 1) == 0 && device_kids_new_pin("9999") == 0 && device_kids_stop() == 0 &&
                device_kids_let_go() == 0,
            "without the parent nothing changes");
      CHECK(device_kids_open("0000") == 0 && !device_kids_parent() && device_kids_set(17, 1) == 0, "a wrong PIN");
      CHECK(device_kids_open("1234") == 1 && device_kids_parent() && device_kids_active(),
            "the right one, offline; the app stays restricted meanwhile");
      CHECK(device_kids_set(12, 1) == 1 && device_kids_limit() == 12 && device_kids_live(),
            "the parent changes the age");
      CHECK(device_kids_set(18, 1) == 0 && device_kids_limit() == 12, "to one that is one");
      CHECK(device_kids_new_pin("12") == 0 && device_kids_new_pin("5678") == 1 && device_kids_pin_ok("5678") &&
                !device_kids_pin_ok("1234") && device_kids_limit() == 12,
            "and the PIN, the rest kept");
      device_kids_parent_end();
      CHECK(!device_kids_parent() && device_kids_stop() == 0 && device_kids_active(), "the parent's turn ends");
      CHECK(device_kids_open("5678") == 1, "the parent again");
    } else if (!strcmp(argv[2], "nv-switch")) {
      CHECK(device_kids_active() && !device_kids_parent() && device_kids_let_go() == 0,
            "a restart in the parent's turn: the PIN again");
      CHECK(device_kids_open("5678") == 1 && device_kids_let_go() == 1, "let go for another profile");
      device_kids_parent_end();
      CHECK(device_kids_active(), "still restricted while the marked profile is the one in use");
      store_set("nvProfile", "1");
      CHECK(!device_kids_active() && device_kids_limit() == -1 && !device_kids_live() && device_kids_marked(2),
            "the other profile is not restricted, the mark stays");
      device_kids_sync();
      CHECK(!device_kids_active() && device_kids_open("5678") == 0 && !device_kids_pin_ok("5678"),
            "nothing to open there");
      CHECK(device_kids_start(1, 0, 0, "4444") == 1 && device_kids_limit() == 0, "a second child, with its own limit");
      CHECK(device_kids_open("5678") == 0 && device_kids_open("4444") == 1 && device_kids_let_go() == 1,
            "and its own PIN");
      store_set("nvProfile", "2");
      device_kids_parent_end();
      device_kids_sync();
      CHECK(device_kids_limit() == 12, "back on the first: restricted by itself, by its own limit");
      store_set("nvProfile", "1");
      CHECK(device_kids_limit() == 12 && device_kids_pin_ok("5678"), "and held");
      device_kids_forget("nv-household-p2");
      CHECK(device_kids_marked(2) && device_kids_limit() == 12,
            "the one in use, deleted elsewhere, is held all the same");
      store_set("nvProfile", "2");
      CHECK(device_kids_open("5678") == 1 && device_kids_stop() == 1, "no longer a Kids profile");
      CHECK(!device_kids_active() && !device_kids_parent() && !device_kids_marked(2) && device_kids_marked(1),
            "only that one");
      store_set("nvOwner", "others");
      store_set("nvProfile", "1");
      device_kids_sync();
      CHECK(!device_kids_active() && !device_kids_marked(1), "another account's profile 1 is not marked");
      device_kids_forget("nv-household-");
      CHECK(!mark("nv-household-p1"), "profiles that were removed leave no mark");
    } else if (!strcmp(argv[2], "st-mark")) {
      int id = sp_add("Child", "Parent");
      sp_select(id);
      CHECK(device_kids_start(id, 7, 0, "1234") == 1 && sp_pin_check(id, ""),
            "a Stremio profile needs no PIN of its own");
      sp_select(SP_MAIN);
      CHECK(sp_current() == id, "no way to another profile");
      sp_pin_set(id, "9999");
      CHECK(sp_pin_check(id, ""), "nor a PIN set by the child");
    } else if (!strcmp(argv[2], "st-hold")) {
      int id = sp_current();
      CHECK(id != SP_MAIN && device_kids_limit() == 7, "held after a restart");
      sp_select(SP_MAIN);
      CHECK(sp_current() == id, "still no way out");
      CHECK(device_kids_open("1234") == 1 && device_kids_let_go() == 1, "the parent");
      sp_select(SP_MAIN);
      device_kids_parent_end();
      CHECK(sp_current() == SP_MAIN && !device_kids_active() && device_kids_marked(id), "chose another profile");
      sp_select(id);
      device_kids_sync();
      CHECK(sp_current() == id && device_kids_limit() == 7, "and the child's again: restricted");
      sp_select(SP_MAIN);
      CHECK(sp_current() == id, "held");
      CHECK(device_kids_open("1234") == 1 && device_kids_stop() == 1 && !device_kids_active(), "ended for good");
    } else if (!strcmp(argv[2], "old-lock")) { /* the lock 3.3.15 left, before anything here has run */
      household(2);
      store_set_node("deviceKidsLock", old_lock(0, 0));
      CHECK(device_kids_limit() == 7 && device_kids_pin_ok("1234") && !device_kids_live(), "it holds as it is");
      store_set("nvProfile", "1");
      CHECK(device_kids_limit() == 7 && device_kids_marked(1), "whatever profile is loaded");
      device_kids_sync();
      CHECK(!store_node("deviceKidsLock") && mark("nv-household-p2") && device_kids_limit() == 7 &&
                device_kids_pin_ok("1234"),
            "it becomes the mark of its profile, and still holds");
    } else if (!strcmp(argv[2], "old-restart")) {
      CHECK(!store_node("deviceKidsLock") && device_kids_limit() == 7, "on disk");
      CHECK(device_kids_open("1234") == 1 && device_kids_let_go() == 1, "its PIN is the parent's");
      device_kids_parent_end();
      CHECK(!device_kids_active() && device_kids_marked(2), "profile 1 was loaded: free, and 2 is a Kids profile");
      /* an old lock with wrong PINs counted, and one nobody can read */
      store_set("nvProfile", "2");
      store_set_node("kidsProfiles", NULL);
      store_set_node("deviceKidsLock", old_lock(7, (long)time(NULL) + 100));
      CHECK(device_kids_exit_wait() > 60, "its wait holds");
      device_kids_sync();
      CHECK(!store_node("deviceKidsLock") && device_kids_exit_wait() > 60 && device_kids_open("1234") == -2,
            "and goes with it");
      /* 3.3.15 was used again after an update, and its lock set again: that one is the later choice */
      store_set_node("kidsProfiles",
                     cJSON_Parse("{\"marks\":{\"nv-household-p2\":{\"pin\":\"0\",\"kidsAge\":12,\"kidsLive\":1}}}"));
      store_set_node("deviceKidsLock", old_lock(0, 0));
      device_kids_sync();
      CHECK(!store_node("deviceKidsLock") && device_kids_active() && device_kids_limit() == 7 && !device_kids_live() &&
                device_kids_pin_ok("1234"),
            "a later old lock goes before the mark");
      store_set_node("kidsProfiles", NULL);
      store_set_node("deviceKidsLock", cJSON_Parse("{\"scope\":7}"));
      device_kids_sync();
      CHECK(device_kids_active() && device_kids_limit() == 0 && !device_kids_live() && store_node("deviceKidsLock"),
            "one that cannot be read is the strictest, and stays");
    } else if (!strcmp(argv[2], "guess")) {
      /* the parent's PIN cannot be tried without end: after 5 misses in a row, a wait, and the right PIN waits too */
      household(2);
      CHECK(device_kids_start(2, 7, 0, "1234") == 1, "guess: marked");
      int free = 1;
      for (int i = 0; i < 4; i++)
        free &= device_kids_open("0000") == 0 && device_kids_exit_wait() == 0;
      CHECK(free, "four misses: no wait yet");
      CHECK(device_kids_open("0000") == 0 && device_kids_exit_wait() > 0 && device_kids_exit_wait() <= 30,
            "the fifth miss: a wait of 30 s");
      CHECK(device_kids_open("1234") == -2 && !device_kids_parent(), "the right PIN is not tried while waiting");
    } else if (!strcmp(argv[2], "guess-restart")) {
      CHECK(device_kids_active() && device_kids_exit_wait() > 0, "the wait survives a restart");
      CHECK(device_kids_open("1234") == -2 && !device_kids_parent(), "still waiting after a restart");
      set_kept("waitUntil", 1); /* (the wait is over) */
      CHECK(device_kids_exit_wait() == 0, "the wait ends");
      CHECK(device_kids_open("0000") == 0 && device_kids_exit_wait() > 30, "the next miss waits longer (60 s)");
      set_kept("waitUntil", 1);
      CHECK(device_kids_open("1234") == -2, "the copy in memory holds the wait when the saved one is lost");
    } else if (!strcmp(argv[2], "guess-end")) {
      set_kept("waitUntil", 1);
      CHECK(device_kids_open("1234") == 1 && device_kids_parent(), "the right PIN after the wait");
      CHECK(!js_num(store_node("kidsProfiles"), "misses", 0), "and the misses are forgotten");
      CHECK(device_kids_stop() == 1 && !device_kids_active(), "ended");
    } else if (!strcmp(argv[2], "failed")) {
      /* a write that fails leaves everything as it was, and the next try goes through */
      if (geteuid() == 0) {
        puts("failed: skipped (root ignores a folder's permissions)");
        return 0;
      }
      household(2);
      CHECK(store_flush(), "the profiles are saved first");
      CHECK(chmod(dir, 0555) == 0, "make the data folder read-only");
      CHECK(device_kids_start(2, 7, 0, "1234") == -1, "start: not saved");
      CHECK(!device_kids_active() && !store_node("kidsProfiles"), "start: nothing changed");
      chmod(dir, 0755);
      CHECK(device_kids_start(2, 7, 0, "1234") == 1 && device_kids_active(), "start: tried again");
      CHECK(device_kids_open("1234") == 1, "the parent");
      chmod(dir, 0555);
      CHECK(device_kids_set(17, 1) == -1 && device_kids_limit() == 7 && !device_kids_live(),
            "set: not saved, as it was");
      CHECK(device_kids_new_pin("5678") == -1 && device_kids_pin_ok("1234"), "new PIN: not saved, the old one holds");
      CHECK(device_kids_let_go() == -1 && device_kids_stop() == -1, "let go, stop: not saved");
      CHECK(device_kids_active() && device_kids_limit() == 7 && device_kids_pin_ok("1234"), "still restricted");
      device_kids_parent_end();
      int n = 0;
      for (int i = 0; i < 5; i++)
        n += device_kids_open("0000") == 0;
      CHECK(n == 5 && device_kids_open("1234") == -2, "wrong PINs that cannot be saved still end in a wait");
      chmod(dir, 0755);
    } else if (!strcmp(argv[2], "failed-old")) { /* 3.3.15's lock on a disk that cannot be written */
      if (geteuid() == 0)
        return 0;
      household(2);
      CHECK(store_commit_node("deviceKidsLock", old_lock(0, 0)), "the old lock");
      chmod(dir, 0555);
      device_kids_sync();
      CHECK(device_kids_limit() == 7 && device_kids_pin_ok("1234") && store_node("deviceKidsLock"),
            "it goes on holding");
      CHECK(device_kids_open("1234") == 1 && device_kids_stop() == -1 && device_kids_active(),
            "and is not lifted unsaved");
      chmod(dir, 0755);
      CHECK(device_kids_stop() == 1 && !device_kids_active() && !store_node("deviceKidsLock"), "tried again");
    } else {
      CHECK(!device_kids_active() && device_kids_limit() == -1 && !device_kids_live(),
            "what the parent ended stays ended");
    }
    printf("%s: %d checks, %d failed\n", argv[2], checks, fails);
    return !!fails;
  }
  store_set_node("user", cJSON_Parse("{\"_id\":\"u/1\",\"email\":\"a@b.c\"}"));

  /* no list: nothing changes for an account that never made a profile */
  CHECK(sp_count() == 0 && sp_current() == 0 && !sp_local_only() && !*sp_name(), "no profiles to begin with");
  sp_select(2);
  CHECK(sp_current() == 0, "nothing to select without a list");
  CHECK(!sp_add("", "Main") && sp_count() == 0, "no name: no profile");

  /* the first one added makes the account's own first, and stays on it, its data untouched */
  put_lib("tt1", "A's film");
  store_set_node("streams", cJSON_Parse("{\"tt1_x\":{\"addon\":\"a\"}}"));
  store_set_node("trackMem", cJSON_Parse("{\"tt1\":{\"a\":{\"lang\":\"en\"}}}"));
  int kid = sp_add("Kids", "Alice");
  CHECK(kid == 2 && sp_count() == 2 && sp_current() == SP_MAIN, "Kids is 2, the account's own is the one in use");
  NvProfile p;
  CHECK(sp_get(0, &p) && p.index == SP_MAIN && !strcmp(p.name, "Alice") && !p.pin, "the account's own, by its name");
  CHECK(sp_get(1, &p) && p.index == 2 && !strcmp(p.name, "Kids") && p.color != 0, "the new one, with a colour");
  CHECK(!strcmp(sp_name(), "Alice") && !sp_local_only(), "the account's own syncs");
  CHECK(cJSON_GetObjectItem(store_node("lib"), "tt1") != NULL, "its data stayed where it was");
  CHECK(sp_add("kids", "x") == 2 && sp_count() == 2, "the same name again: the same profile, not another");
  char *before = cJSON_PrintUnformatted(store_node("lib"));
  char *beforeStreams = cJSON_PrintUnformatted(store_node("streams"));

  store_set("adOn_sports", "off");

  /* switching: each its own list, progress and streams, and back exactly */
  sp_select(kid);
  CHECK(sp_current() == kid && sp_local_only() && !strcmp(sp_name(), "Kids"), "Kids in use, and local only");
  CHECK(!store_node("lib") && !store_node("streams"), "a new profile starts empty");
  CHECK(cJSON_IsArray(store_node("spProfiles")) && store_node("user"), "the list and the account stay");
  CHECK(!store_node("trackMem"), "Kids does not inherit the tracks the account's own remembered");
  put_lib("tt2", "Cartoon");
  store_set("recsLang1", "hi");
  CHECK(!strcmp(store_get("adOn_sports", ""), "off"), "a new profile starts with the addons as they are switched");
  store_remove("adOn_sports");
  store_set("adOn_films", "off");
  store_set_node("trackMem", cJSON_Parse("{\"tt2\":{\"a\":{\"lang\":\"hi\"}}}"));
  for (int i = 0; i < 20; i++) {
    sp_select(SP_MAIN);
    char *now = cJSON_PrintUnformatted(store_node("lib")), *ns = cJSON_PrintUnformatted(store_node("streams"));
    CHECK(now && !strcmp(now, before) && ns && !strcmp(ns, beforeStreams), "the account's own is back byte for byte");
    CHECK(!strcmp(store_get("recsLang1", ""), ""), "and Kids' language did not follow");
    CHECK(!strcmp(store_get("adOn_sports", ""), "off") && !store_get("adOn_films", NULL),
          "and the addon it switched off is off, not the one Kids did");
    CHECK(!cJSON_GetObjectItem(store_node("trackMem"), "tt2") && cJSON_GetObjectItem(store_node("trackMem"), "tt1"),
          "and Kids' remembered tracks did not follow, the account's own did");
    free(now);
    free(ns);
    sp_select(kid);
    CHECK(cJSON_GetObjectItem(store_node("lib"), "tt2") != NULL && !cJSON_GetObjectItem(store_node("lib"), "tt1"),
          "Kids has its own title only");
    CHECK(!strcmp(store_get("recsLang1", ""), "hi"), "and its language");
    CHECK(!strcmp(store_get("adOn_films", ""), "off") && !store_get("adOn_sports", NULL), "and its addons");
    CHECK(cJSON_GetObjectItem(store_node("trackMem"), "tt2") && !cJSON_GetObjectItem(store_node("trackMem"), "tt1"),
          "and its own remembered tracks only");
  }
  free(before);
  free(beforeStreams);
  CHECK(store_node("user") != NULL, "the account is not part of a profile");

  /* the PIN */
  CHECK(sp_pin_check(kid, "1234"), "no PIN: any is fine");
  CHECK(device_kids_limit() == -1 && device_kids_start(kid, 7, 0, "") == 0, "a Kids profile takes a parent PIN");
  sp_pin_set(kid, "9999");
  CHECK(device_kids_start(kid, 12, 1, "1234") == 1 && device_kids_limit() == 12 && device_kids_live(),
        "its own, whatever the profile's is");
  sp_select(SP_MAIN);
  sp_pin_set(kid, "");
  CHECK(sp_current() == kid && !sp_pin_check(kid, ""), "no switch, and the profile's PIN stays");
  CHECK(device_kids_open("9999") == 0 && device_kids_open("1234") == 1, "the profile's PIN is not the parent's");
  CHECK(device_kids_stop() == 1 && device_kids_limit() == -1, "the parent ends it");
  sp_pin_set(kid, "1234");
  CHECK(!kids_allowed(NULL, 12) && !kids_allowed(&(Rating){.rating="G"}, 12), "unknown or other region");
  CHECK(kids_allowed(&(Rating){ .rating = "TV-Y7", .certified = 1, .certifiedAge = 7 }, 7), "boundary");
  CHECK(!kids_allowed(&(Rating){ .rating = "TV-14", .certified = 1, .certifiedAge = 14 }, 13), "over ceiling");
  CHECK(!kids_allowed(&(Rating){ .rating = "NR" }, 16), "unrated");
  CHECK(!kids_allowed(&(Rating){ .rating = "G", .certified = 0 }, 16),
        "a rating that was not certified in the country and kind");
  CHECK(kids_allowed(&(Rating){ .rating = "12+", .certified = 1, .certifiedAge = 12 }, 12), "regional age");
  Rating local = { .rating = "TV-Y7", .certified = 1, .certifiedAge = 7 };
  CHECK(kids_video_allowed("series", "tt1", &local, 7, 0, "series", "tt1", "tt1:2:3"), "resume episode");
  CHECK(!kids_video_allowed("series", "tt1", &local, 7, 0, "series", "tt1", "tt11:2:3"), "foreign episode");
  CHECK(!kids_video_allowed("series", "tt1", &local, 7, 0, "series", "tt1", "tt1:2:x"), "invalid episode");
  CHECK(!kids_video_allowed("movie", "tt1", &local, 7, 0, "movie", "tt2", "tt2"), "direct link");
  CHECK(!kids_video_allowed("movie", "tt1", &local, 6, 0, "movie", "tt1", "tt1"), "lowered limit");
  CHECK(!kids_video_allowed("tv", "ch", NULL, 7, 0, "tv", "ch", "ch"), "TV off");
  CHECK(kids_video_allowed("tv", "ch", NULL, 7, 1, "tv", "ch", "ch"), "TV on");
  CHECK(sp_get(1, &p) && p.pin, "the list says it is locked");
  CHECK(sp_pin_check(kid, "1234") && !sp_pin_check(kid, "1235") && !sp_pin_check(kid, ""), "only its PIN opens it");
  CHECK(sp_pin_check(SP_MAIN, "1234") && sp_get(0, &p) && !p.pin, "another profile is not locked by it");
  char *kept = cJSON_PrintUnformatted(store_node("spProfiles"));
  CHECK(kept && !strstr(kept, "1234"), "the PIN itself is not kept");
  free(kept);
  sp_pin_set(kid, "");
  CHECK(sp_pin_check(kid, "x") && sp_get(1, &p) && !p.pin, "no PIN again");

  /* a name and a colour of its own */
  CHECK(!sp_rename(kid, "") && !sp_rename(kid, "alice") && !sp_rename(kid, "ALICE"), "no name, or another's: refused");
  CHECK(sp_rename(kid, "Junior") && sp_get(1, &p) && !strcmp(p.name, "Junior"), "renamed");
  CHECK(sp_rename(kid, "junior") && sp_rename(kid, "Kids") && !strcmp(sp_name(), "Kids"), "its own name again is fine");
  sp_set_color(kid, 0x43A047);
  CHECK(sp_get(1, &p) && p.color == 0x43A047 && sp_get(0, &p) && p.color != 0x43A047, "its colour, not another's");
  sp_set_color(kid, 0xFFFFFFFFu);
  CHECK(sp_get(1, &p) && p.color == 0xFFFFFF, "a colour is kept to its three bytes");
  CHECK(!sp_rename(9, "Nine"), "one that is not there");

  /* adding up to the limit, removing */
  CHECK(sp_add("Three", "x") == 3 && sp_add("Four", "x") == 4 && sp_add("Five", "x") == 5 && sp_add("Six", "x") == 6,
        "up to six");
  CHECK(sp_add("Seven", "x") == 0 && sp_count() == SP_MAX, "no seventh");
  CHECK(!sp_remove(SP_MAIN), "the account's own cannot go");
  CHECK(!sp_remove(kid), "the one in use cannot go");
  CHECK(!sp_remove(9), "one that is not there cannot go");
  sp_select(3);
  put_lib("tt3", "Three's");
  sp_select(SP_MAIN);
  char s3[160], d[1300];
  sp_scope(3, s3, sizeof s3);
  CHECK(has_file(dir, s3), "Three's data waits in a file");
  CHECK(sp_remove(3) && sp_count() == SP_MAX - 1 && !has_file(dir, s3), "removed with its data");
  CHECK(sp_add("Again", "x") == 3, "its place is used again");
  sp_select(3);
  CHECK(!store_node("lib"), "and never with the old one's data");
  sp_select(SP_MAIN);
  for (int i = 2; i <= SP_MAX; i++)
    sp_remove(i);
  CHECK(sp_count() == 0 && sp_current() == 0 && !sp_local_only(), "only the account's own left: no list, as at first");
  CHECK(cJSON_GetObjectItem(store_node("lib"), "tt1") != NULL, "and its data is where it was");
  snprintf(d, sizeof d, "%s/acct", dir);

  /* the list goes with the account when it is set aside, and signing out leaves nothing */
  sp_add("Kids", "Alice");
  sp_select(2);
  put_lib("tt2", "Cartoon");
  sp_select(SP_MAIN);
  sp_forget();
  CHECK(sp_count() == 0 && sp_current() == 0, "signed out: no profiles");
  sp_scope(2, s3, sizeof s3);
  CHECK(!has_file(dir, s3), "and no file of theirs");

  /* profiles made while the account's details had not come: they keep their data and PINs once the details are here */
  store_remove("user");
  sp_add("Kids", "Main");
  sp_pin_set(2, "1234");
  sp_select(2);
  put_lib("tt2", "Cartoon");
  sp_select(SP_MAIN);
  for (int i = 0; i < 2; i++) { /* (and when they come once more) */
    cJSON *u = cJSON_Parse("{\"_id\":\"late\",\"email\":\"a@test\"}");
    sp_keep_scope(u);
    store_set_node("user", u);
  }
  CHECK(sp_pin_check(2, "1234") && !sp_pin_check(2, "1235"), "the account's name came late: the PIN still opens");
  sp_select(2);
  CHECK(cJSON_GetObjectItem(store_node("lib"), "tt2") != NULL, "and the profile has its own list");
  sp_select(SP_MAIN);
  sp_forget();
  store_set_node("user", cJSON_Parse("{\"_id\":\"next\"}"));
  cJSON *u = cJSON_Parse("{\"_id\":\"next\"}");
  sp_keep_scope(u);
  CHECK(!cJSON_GetObjectItem(u, "spOwner"), "no profiles made without a name: nothing is noted");
  cJSON_Delete(u);
  printf("%d checks, %d failed\n", checks, fails);
  return fails != 0;
}

/* Kids profiles (see kidslock.h). */
#include "core/kidslock.h"
#include "core/prof.h"
#include "core/stprof.h"
#include "core/store.h"
#include "core/json.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

#define OLD_KEY "deviceKidsLock" /* {scope: "kids-<profile's scope>", pin, profile, kidsAge, kidsLive} */
#define KEY "kidsProfiles" /* {on: <scope>, misses, waitUntil, marks: {<scope>: {pin, kidsAge, kidsLive}}} */

static int parentHere;

static const cJSON *root(void) {
  return store_node(KEY);
}
static const cJSON *mark_of(const char *scope) {
  const cJSON *m = *scope ? cJSON_GetObjectItemCaseSensitive(js_obj(root(), "marks"), scope) : NULL;
  return cJSON_IsObject(m) ? m : NULL;
}
static const char *old_scope(const cJSON *old) {
  const char *s = js_str(old, "scope", "");
  return !strncmp(s, "kids-", 5) ? s + 5 : "";
}
/* the restriction in force: its record, and the scope its PIN is hashed with */
static const cJSON *rec(const char **scope) {
  static char cur[180];
  const cJSON *old = store_node(OLD_KEY), *m;
  const char *s = old ? old_scope(old) : js_str(root(), "on", "");
  if ((m = old ? old : mark_of(s))) {
    *scope = s;
    return m;
  }
  prof_scope(cur, sizeof cur);
  *scope = cur;
  return mark_of(cur);
}
int device_kids_active(void) {
  static unsigned seen;
  static int known, on; /* (asked for on every frame: worked out again when the store moved) */
  if (!known || seen != store_serial()) {
    const char *s;
    known = 1;
    seen = store_serial();
    on = rec(&s) != NULL;
  }
  return on;
}
int device_kids_limit(void) {
  const char *s;
  const cJSON *l = rec(&s);
  if (!l)
    return -1;
  int age = (int)js_num(l, "kidsAge", 0); /* (a record without a readable ceiling is the strictest) */
  return age < 0 ? 0 : age > 17 ? 17 : age;
}
int device_kids_live(void) {
  const char *s;
  return js_num(rec(&s), "kidsLive", 0) == 1;
}
static void digest(const char *scope, const char *pin, char *out, size_t cap) {
  char s[200];
  snprintf(s, sizeof s, "kids-%s", scope);
  sp_pin_digest(s, pin, out, cap);
}
int device_kids_pin_ok(const char *pin) {
  const char *s;
  const cJSON *l = rec(&s);
  if (!l || !pin)
    return 0;
  char h[24];
  digest(s, pin, h, sizeof h);
  return !strcmp(h, js_str(l, "pin", ""));
}
int device_kids_marked(int index) {
  char s[160];
  if (index < 1)
    return 0;
  if (prof_local())
    sp_scope(index, s, sizeof s);
  else
    nv_scope(index, s, sizeof s);
  return mark_of(s) || (device_kids_active() && index == prof_current());
}
static int pin_valid(const char *pin) {
  return pin && strlen(pin) >= 4 && strlen(pin) <= 8 && !pin[strspn(pin, "0123456789")];
}

/* ---- changing the record: a copy is changed, and takes its place once it is on disk ---- */
static cJSON *copy(void) {
  cJSON *o = root() ? cJSON_Duplicate(root(), 1) : cJSON_CreateObject();
  if (o && !js_obj(o, "marks") && !cJSON_AddObjectToObject(o, "marks")) {
    cJSON_Delete(o);
    o = NULL;
  }
  return o;
}
static int put(cJSON *o, const char *k, cJSON *v) {
  cJSON_DeleteItemFromObjectCaseSensitive(o, k);
  if (v && cJSON_AddItemToObject(o, k, v))
    return 1;
  cJSON_Delete(v);
  return 0;
}
static int commit(cJSON *o, int ok) {
  if (!o || !ok) {
    cJSON_Delete(o);
    return -1;
  }
  return store_commit_node(KEY, o) ? 1 : -1;
}
static int put_mark(cJSON *o, const char *scope, const char *pinHash, int age, int live) {
  cJSON *m = cJSON_CreateObject();
  int ok = m && cJSON_AddStringToObject(m, "pin", pinHash) && cJSON_AddNumberToObject(m, "kidsAge", age) &&
           cJSON_AddNumberToObject(m, "kidsLive", !!live);
  if (!ok) {
    cJSON_Delete(m);
    return 0;
  }
  return put((cJSON *)js_obj(o, "marks"), scope, m);
}
static int old_gone(void) {
  return !store_node(OLD_KEY) || store_commit_node(OLD_KEY, NULL);
}
/* 3.3.15's lock: the profile it was set for is marked and held, then the lock goes; until both are saved it holds. It
   goes before a mark already there: 3.3.15 was used again since, and this is the later choice */
static void adopt(const cJSON *old) {
  char s[180];
  snprintf(s, sizeof s, "%s", old_scope(old));
  if (!*s || !*js_str(old, "pin", ""))
    return; /* (one that cannot be read stays, the strictest) */
  cJSON *o = copy();
  int ok = o && put_mark(o, s, js_str(old, "pin", ""), device_kids_limit(), device_kids_live()) &&
           put(o, "on", cJSON_CreateString(s));
  if (ok && js_num(old, "misses", 0) > 0)
    ok = put(o, "misses", cJSON_CreateNumber(js_num(old, "misses", 0))) &&
         put(o, "waitUntil", cJSON_CreateNumber(js_num(old, "waitUntil", 0)));
  if (commit(o, ok) == 1)
    old_gone();
}
void device_kids_sync(void) {
  const cJSON *old = store_node(OLD_KEY);
  if (old) {
    adopt(old);
    return;
  }
  char cur[180];
  if (parentHere || *js_str(root(), "on", "") || !prof_scope(cur, sizeof cur) || !mark_of(cur))
    return;
  cJSON *o = copy();
  commit(o, o && put(o, "on", cJSON_CreateString(cur)));
}
int device_kids_start(int index, int age, int live, const char *pin) {
  char s[180], h[24];
  if (device_kids_active() || index < 1 || index != prof_current() || age < 0 || age > 17 || !pin_valid(pin) ||
      !prof_scope(s, sizeof s))
    return 0;
  digest(s, pin, h, sizeof h);
  cJSON *o = copy();
  int ok = o && put_mark(o, s, h, age, live) && put(o, "on", cJSON_CreateString(s));
  if (o) {
    cJSON_DeleteItemFromObjectCaseSensitive(o, "misses");
    cJSON_DeleteItemFromObjectCaseSensitive(o, "waitUntil");
  }
  return commit(o, ok);
}

/* ---- the parent's PIN ---- */
/* wrong PINs: after 5 in a row, a wait that doubles with each further miss (30 s up to 32 min), kept on disk so that
   turning the device off and on does not reset it, and in memory in case the disk cannot be written */
#define KIDS_FREE_MISSES 5
#define KIDS_WAIT_MAX (30L << 6)
static int memMisses;
static long memWaitUntil;
static double kept(const char *k) {
  double a = js_num(root(), k, 0), b = js_num(store_node(OLD_KEY), k, 0);
  return a > b ? a : b;
}
static long wait_left(void) {
  long now = (long)time(NULL), until = (long)kept("waitUntil");
  if (memWaitUntil > until)
    until = memWaitUntil;
  long left = until - now;
  return left <= 0 ? 0 : left > KIDS_WAIT_MAX ? KIDS_WAIT_MAX : left; /* (a clock set back cannot stretch it) */
}
int device_kids_exit_wait(void) {
  return device_kids_active() ? (int)wait_left() : 0;
}
static void count_miss(void) {
  int misses = (int)kept("misses");
  if (memMisses > misses)
    misses = memMisses;
  memMisses = ++misses;
  long until = 0;
  if (misses >= KIDS_FREE_MISSES) {
    int k = misses - KIDS_FREE_MISSES;
    until = (long)time(NULL) + (30L << (k < 6 ? k : 6));
    memWaitUntil = until;
  }
  cJSON *o = copy();
  /* (not saved: the copy in memory still holds the wait until the app closes) */
  commit(o,
         o && put(o, "misses", cJSON_CreateNumber(misses)) && put(o, "waitUntil", cJSON_CreateNumber((double)until)));
}
int device_kids_open(const char *pin) {
  if (!device_kids_active())
    return 0;
  if (wait_left() > 0)
    return -2;
  if (!device_kids_pin_ok(pin)) {
    count_miss();
    return 0;
  }
  memMisses = 0;
  memWaitUntil = 0;
  device_kids_sync(); /* (an old lock whose mark could not be saved until now) */
  if (js_num(root(), "misses", 0) > 0) {
    cJSON *o = copy();
    if (o) {
      cJSON_DeleteItemFromObjectCaseSensitive(o, "misses");
      cJSON_DeleteItemFromObjectCaseSensitive(o, "waitUntil");
    }
    commit(o, 1);
  }
  parentHere = 1;
  return 1;
}
int device_kids_parent(void) {
  return parentHere && device_kids_active();
}
void device_kids_parent_end(void) {
  parentHere = 0;
}
static int change(int age, int live, const char *pin) {
  const char *s;
  if (store_node(OLD_KEY)) {
    device_kids_sync();
    if (store_node(OLD_KEY)) /* (it would go before the change) */
      return -1;
  }
  const cJSON *m = rec(&s);
  if (!device_kids_parent() || !m)
    return 0;
  char scope[180], h[24];
  snprintf(scope, sizeof scope, "%s", s);
  snprintf(h, sizeof h, "%s", js_str(m, "pin", ""));
  if (pin)
    digest(scope, pin, h, sizeof h);
  if (!*scope)
    return -1;
  cJSON *o = copy();
  return commit(o, o && put_mark(o, scope, h, age, live));
}
int device_kids_set(int age, int live) {
  return age < 0 || age > 17 ? 0 : change(age, live, NULL);
}
int device_kids_new_pin(const char *pin) {
  return pin_valid(pin) ? change(device_kids_limit(), device_kids_live(), pin) : 0;
}
/* the old lock goes first: with it still there the restriction would come back */
static int release(int unmark) {
  const char *s;
  if (!device_kids_parent() || !rec(&s))
    return 0;
  char scope[180];
  snprintf(scope, sizeof scope, "%s", s);
  device_kids_sync();
  if (!old_gone())
    return -1;
  cJSON *o = copy();
  if (o) {
    cJSON_DeleteItemFromObjectCaseSensitive(o, "on");
    if (unmark)
      cJSON_DeleteItemFromObjectCaseSensitive((cJSON *)js_obj(o, "marks"), scope);
  }
  return commit(o, 1);
}
int device_kids_stop(void) {
  int r = release(1);
  if (r == 1)
    parentHere = 0;
  return r;
}
int device_kids_let_go(void) {
  return release(0);
}
/* the one in force stays, whoever deleted its profile: until a parent leaves it with the PIN */
static int in_force(const char *scope) {
  char cur[180];
  return !strcmp(scope, js_str(root(), "on", "")) ||
         (!parentHere && prof_scope(cur, sizeof cur) && !strcmp(scope, cur));
}
void device_kids_forget(const char *prefix) {
  const cJSON *marks = js_obj(root(), "marks"), *m;
  int any = 0;
  size_t n = strlen(prefix);
  cJSON_ArrayForEach(m, marks)
    any |= !strncmp(m->string, prefix, n) && !in_force(m->string);
  if (!any)
    return;
  cJSON *o = copy();
  cJSON *l = o ? (cJSON *)js_obj(o, "marks") : NULL;
  for (cJSON *x = l ? l->child : NULL, *next; x; x = next) {
    next = x->next;
    if (!strncmp(x->string, prefix, n) && !in_force(x->string))
      cJSON_Delete(cJSON_DetachItemViaPointer(l, x));
  }
  commit(o, 1);
}

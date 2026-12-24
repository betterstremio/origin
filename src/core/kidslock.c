/* The TV's Kids lock (see kidslock.h). */
#include "core/kidslock.h"
#include "core/prof.h"
#include "core/stprof.h"
#include "core/store.h"
#include "core/json.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

#define LOCK_KEY "deviceKidsLock"

static const cJSON *lock(void) {
  return store_node(LOCK_KEY);
}
int device_kids_active(void) {
  return lock() != NULL;
}
int device_kids_limit(void) {
  const cJSON *l = lock();
  if (!l)
    return -1;
  int age = (int)js_num(l, "kidsAge", 0); /* (a lock without a readable ceiling is the strictest) */
  return age < 0 ? 0 : age > 17 ? 17 : age;
}
int device_kids_live(void) {
  return device_kids_active() && js_num(lock(), "kidsLive", 0) == 1;
}
static void digest(const char *scope, const char *pin, char *out, size_t cap) {
  sp_pin_digest(scope, pin, out, cap);
}
int device_kids_pin_ok(const char *pin) {
  const cJSON *l = lock();
  if (!l || !pin)
    return 0;
  char h[24];
  digest(js_str(l, "scope", ""), pin, h, sizeof h);
  return !strcmp(h, js_str(l, "pin", ""));
}
static int parent_pin_valid(const char *pin) {
  return pin && strlen(pin) >= 4 && strlen(pin) <= 8 && !pin[strspn(pin, "0123456789")];
}
int device_kids_start(int index, int age, int live, const char *pin) {
  if (device_kids_active() || index < 1 || index != prof_current() || age < 0 || age > 17 || !pin)
    return 0;
  if (prof_local() ? !sp_has_pin(index) || !sp_pin_check(index, pin) : !parent_pin_valid(pin))
    return 0;
  char base[160], scope[180], hash[24];
  if (!prof_scope(base, sizeof base))
    return 0;
  snprintf(scope, sizeof scope, "kids-%s", base);
  digest(scope, pin, hash, sizeof hash);
  cJSON *l = cJSON_CreateObject();
  if (!l || !cJSON_AddStringToObject(l, "scope", scope) || !cJSON_AddStringToObject(l, "pin", hash) ||
      !cJSON_AddNumberToObject(l, "profile", index) || !cJSON_AddNumberToObject(l, "kidsAge", age) ||
      !cJSON_AddNumberToObject(l, "kidsLive", !!live)) {
    cJSON_Delete(l);
    return -1;
  }
  return store_commit_node(LOCK_KEY, l) ? 1 : -1;
}
/* wrong parent PINs: after 5 in a row, a wait that doubles with each further miss (30 s up to 32 min), kept in the lock
   so that turning the TV off and on does not reset it, and in memory in case the disk cannot be written */
#define KIDS_FREE_MISSES 5
#define KIDS_WAIT_MAX (30L << 6)
static int memMisses;
static long memWaitUntil;
static long wait_left(void) {
  long now = (long)time(NULL), until = (long)js_num(lock(), "waitUntil", 0);
  if (memWaitUntil > until)
    until = memWaitUntil;
  long left = until - now;
  return left <= 0 ? 0 : left > KIDS_WAIT_MAX ? KIDS_WAIT_MAX : left; /* (a clock set back cannot stretch it) */
}
int device_kids_exit_wait(void) {
  return device_kids_active() ? (int)wait_left() : 0;
}
static void count_miss(void) {
  int misses = (int)js_num(lock(), "misses", 0);
  if (memMisses > misses)
    misses = memMisses;
  memMisses = ++misses;
  long until = 0;
  if (misses >= KIDS_FREE_MISSES) {
    int k = misses - KIDS_FREE_MISSES;
    until = (long)time(NULL) + (30L << (k < 6 ? k : 6));
    memWaitUntil = until;
  }
  cJSON *l = cJSON_Duplicate(lock(), 1);
  if (!l)
    return;
  cJSON_DeleteItemFromObjectCaseSensitive(l, "misses");
  cJSON_DeleteItemFromObjectCaseSensitive(l, "waitUntil");
  cJSON_AddNumberToObject(l, "misses", misses);
  if (until)
    cJSON_AddNumberToObject(l, "waitUntil", (double)until);
  store_commit_node(LOCK_KEY, l); /* (not saved: the copy in memory still holds the wait until the app closes) */
}
int device_kids_exit(const char *pin) {
  if (!device_kids_active())
    return 0;
  if (wait_left() > 0)
    return -2;
  if (!device_kids_pin_ok(pin)) {
    count_miss();
    return 0;
  }
  if (!store_commit_node(LOCK_KEY, NULL))
    return -1;
  memMisses = 0;
  memWaitUntil = 0;
  return 1;
}

/* The TV's Kids lock (see kidslock.h). */
#include "core/kidslock.h"
#include "core/prof.h"
#include "core/stprof.h"
#include "core/store.h"
#include "core/json.h"
#include <stdio.h>
#include <string.h>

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
int device_kids_exit(const char *pin) {
  if (!device_kids_pin_ok(pin))
    return 0;
  return store_commit_node(LOCK_KEY, NULL) ? 1 : -1;
}

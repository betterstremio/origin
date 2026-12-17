/* Stremio profiles on this device (see stprof.h). The list is "spProfiles" in the store (an array of
   {i, name, color, pin}) and the one in use "spProfile". Both travel with the account's other keys when the Nuvio
   account is switched to (core/nuvio.c's ACCT_KEYS), so the profiles stay with the account they belong to. */
#include "core/stprof.h"
#include "core/store.h"
#include "core/json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static const char *const KEYS[] = { "lib",       "streams",   "recsDismissed", "recsDismissedTT", "cwDismissed",
                                    "recsLang1", "recsLang2", "recsLang3",     "recsLang4",       "recsLang5",
                                    "recsLang6", "recsLang7", "recsLang8", "trackMem" };
const char *const *sp_keys(int *n) {
  *n = (int)(sizeof KEYS / sizeof *KEYS);
  return KEYS;
}
static const unsigned COLORS[SP_MAX + 1] = { 0x1E88E5, 0x1E88E5, 0xE53935, 0x43A047, 0xFB8C00, 0x8E24AA, 0x00ACC1 };

static const cJSON *list(void) {
  const cJSON *a = store_node("spProfiles");
  return cJSON_IsArray(a) ? a : NULL;
}
int sp_count(void) {
  return cJSON_GetArraySize(list());
}
int sp_get(int i, NvProfile *o) {
  const cJSON *p = cJSON_GetArrayItem(list(), i);
  if (!p)
    return 0;
  memset(o, 0, sizeof *o);
  o->index = (int)js_num(p, "i", 0);
  snprintf(o->name, sizeof o->name, "%s", js_str(p, "name", ""));
  o->color = (unsigned)js_num(p, "color", 0x1E88E5);
  o->pin = *js_str(p, "pin", "") != 0;
  return 1;
}
int sp_current(void) {
  return sp_count() ? atoi(store_get("spProfile", "0")) : 0;
}
const char *sp_name(void) {
  static char nm[64];
  NvProfile p;
  int cur = sp_current();
  nm[0] = 0;
  for (int i = 0; cur && sp_get(i, &p); i++)
    if (p.index == cur)
      snprintf(nm, sizeof nm, "%s", p.name);
  return nm;
}
int sp_local_only(void) {
  int cur = sp_current();
  return cur && cur != SP_MAIN;
}
void sp_scope(int id, char *out, size_t cap) {
  char o[96];
  size_t k = 0;
  for (const char *p = js_str(store_node("user"), "_id", "x"); *p && k + 1 < sizeof o; p++)
    if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '-')
      o[k++] = *p;
  o[k] = 0;
  snprintf(out, cap, "sp-%s-p%d", o, id);
}
/* the PIN is kept as a hash of itself and the profile (a lock for the household, not a secret from someone who can
   read the files) */
static void pin_hash(int id, const char *pin, char *out, size_t cap) {
  unsigned long long h = 1469598103934665603ULL;
  char s[160];
  sp_scope(id, s, sizeof s);
  for (const char *p = s; *p; p++)
    h = (h ^ (unsigned char)*p) * 1099511628211ULL;
  for (const char *p = pin; *p; p++)
    h = (h ^ (unsigned char)*p) * 1099511628211ULL;
  snprintf(out, cap, "%016llx", h);
}
static cJSON *row(int id, const char *name) {
  cJSON *o = cJSON_CreateObject();
  cJSON_AddNumberToObject(o, "i", id);
  cJSON_AddStringToObject(o, "name", name);
  cJSON_AddNumberToObject(o, "color", COLORS[id]);
  return o;
}
static cJSON *find_row(int id) {
  const cJSON *p;
  cJSON_ArrayForEach(p, list())
    if ((int)js_num(p, "i", 0) == id)
      return (cJSON *)p;
  return NULL;
}
static void set_current(int id) {
  char v[16];
  snprintf(v, sizeof v, "%d", id);
  store_set("spProfile", v);
}
int sp_add(const char *name, const char *mainName) {
  char nm[64];
  snprintf(nm, sizeof nm, "%s", name ? name : "");
  if (!*nm)
    return 0;
  const cJSON *p;
  cJSON_ArrayForEach(p, list())
    if (!strcasecmp(js_str(p, "name", ""), nm))
      return (int)js_num(p, "i", 0);
  if (sp_count() >= SP_MAX)
    return 0;
  int used[SP_MAX + 1] = { 0 }, id = 0;
  cJSON_ArrayForEach(p, list()) {
    int i = (int)js_num(p, "i", 0);
    if (i >= 1 && i <= SP_MAX)
      used[i] = 1;
  }
  for (int i = SP_MAIN + 1; i <= SP_MAX && !id; i++)
    if (!used[i])
      id = i;
  if (!id)
    return 0;
  cJSON *a = cJSON_CreateArray();
  if (!a)
    return 0;
  int first = !sp_count();
  if (first)
    cJSON_AddItemToArray(a, row(SP_MAIN, mainName && *mainName ? mainName : "Main"));
  else
    cJSON_ArrayForEach(p, list())
      cJSON_AddItemToArray(a, cJSON_Duplicate(p, 1));
  cJSON_AddItemToArray(a, row(id, nm));
  if (!store_set_node("spProfiles", a))
    return 0;
  if (first)
    set_current(SP_MAIN); /* (the data now in use is the account's own: it stays) */
  char s[160];
  sp_scope(id, s, sizeof s);
  store_scope_forget(s); /* (never an old profile's data in a freed slot) */
  return id;
}
void sp_select(int id) {
  int cur = sp_current();
  if (!cur || cur == id || !find_row(id) || sp_kids_limit() >= 0)
    return;
  char from[160], to[160];
  int n;
  const char *const *k = sp_keys(&n);
  sp_scope(cur, from, sizeof from);
  sp_scope(id, to, sizeof to);
  store_scope_swap(from, to, k, n);
  set_current(id);
}
int sp_remove(int id) {
  if (id == SP_MAIN || id == sp_current() || !find_row(id))
    return 0;
  cJSON *a = cJSON_CreateArray();
  if (!a)
    return 0;
  const cJSON *p;
  cJSON_ArrayForEach(p, list())
    if ((int)js_num(p, "i", 0) != id)
      cJSON_AddItemToArray(a, cJSON_Duplicate(p, 1));
  char s[160];
  sp_scope(id, s, sizeof s);
  store_scope_forget(s);
  if (cJSON_GetArraySize(a) == 1) { /* only the account's own left: no list at all, as before the first was added */
    cJSON_Delete(a);
    store_remove("spProfiles");
    store_remove("spProfile");
    return 1;
  }
  return store_set_node("spProfiles", a);
}
int sp_rename(int id, const char *name) {
  cJSON *r = find_row(id);
  if (!r || !name || !*name)
    return 0;
  const cJSON *p;
  cJSON_ArrayForEach(p, list())
    if ((int)js_num(p, "i", 0) != id && !strcasecmp(js_str(p, "name", ""), name))
      return 0;
  cJSON_DeleteItemFromObjectCaseSensitive(r, "name");
  cJSON_AddStringToObject(r, "name", name);
  store_set_node("spProfiles", (cJSON *)list());
  return 1;
}
void sp_set_color(int id, unsigned rgb) {
  cJSON *r = find_row(id);
  if (!r)
    return;
  cJSON_DeleteItemFromObjectCaseSensitive(r, "color");
  cJSON_AddNumberToObject(r, "color", rgb & 0xFFFFFF);
  store_set_node("spProfiles", (cJSON *)list());
}
int sp_pin_check(int id, const char *pin) {
  const char *h = js_str(find_row(id), "pin", "");
  if (!*h)
    return 1;
  char c[24];
  pin_hash(id, pin ? pin : "", c, sizeof c);
  return !strcmp(h, c);
}
int sp_kids_limit(void) {
  int id = sp_current();
  return id ? (int)js_num(find_row(id), "kidsAge", -1) : -1;
}
int sp_kids_live(void) {
  return sp_kids_limit() >= 0 && js_num(find_row(sp_current()), "kidsLive", 0) == 1;
}
int sp_kids_set(int id, int age, int live, const char *pin) {
  cJSON *r = find_row(id);
  if (!r || id != sp_current() || age < -1 || age > 17 || !*js_str(r, "pin", "") || !sp_pin_check(id, pin))
    return 0;
  /* Commit both settings together so a failed allocation keeps the previous lock. */
  cJSON *copy = cJSON_Duplicate(list(), 1);
  if (!copy)
    return 0;
  cJSON *p;
  cJSON_ArrayForEach(p, copy)
    if ((int)js_num(p, "i", 0) == id) {
      cJSON_DeleteItemFromObjectCaseSensitive(p, "kidsLive");
      cJSON_DeleteItemFromObjectCaseSensitive(p, "kidsAge");
      if (age >= 0 && (!cJSON_AddNumberToObject(p, "kidsAge", age) ||
                       (live && !cJSON_AddNumberToObject(p, "kidsLive", 1))))
        break;
      return store_set_node("spProfiles", copy);
    }
  cJSON_Delete(copy);
  return 0;
}
void sp_pin_set(int id, const char *pin) {
  if (js_num(find_row(id), "kidsAge", -1) >= 0)
    return;
  cJSON *r = find_row(id);
  if (!r)
    return;
  cJSON_DeleteItemFromObjectCaseSensitive(r, "pin");
  if (pin && *pin) {
    char c[24];
    pin_hash(id, pin, c, sizeof c);
    cJSON_AddStringToObject(r, "pin", c);
  }
  store_set_node("spProfiles", (cJSON *)list());
}
void sp_forget(void) {
  store_scope_forget("sp-");
  store_remove("spProfiles");
  store_remove("spProfile");
}

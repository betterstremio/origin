/* "Not interested" (see hidden.h). */
#include "core/hidden.h"
#include "core/json.h"
#include "core/store.h"
#include <stdlib.h>
#include <string.h>

#define KEY "recsDismissedTT"
#define KEY_TMDB "recsDismissed"

static unsigned long long *tab; /* a hash of each title, sorted */
static int ntab, total;
static unsigned version;

static int by_itself(const char *id) {
  return !strncmp(id, "tt", 2);
}
static unsigned long long title_hash(const char *type, const char *id) {
  unsigned long long h = 1469598103934665603ULL;
  for (const char *p = by_itself(id) || !type ? "" : type; *p; p++)
    h = (h ^ (unsigned char)*p) * 1099511628211ULL;
  h = (h ^ '\n') * 1099511628211ULL;
  for (const char *p = id; *p; p++)
    h = (h ^ (unsigned char)*p) * 1099511628211ULL;
  return h;
}
static int cmp_hash(const void *a, const void *b) {
  unsigned long long x = *(const unsigned long long *)a, y = *(const unsigned long long *)b;
  return x < y ? -1 : x > y;
}
const cJSON *hidden_list(void) {
  const cJSON *l = store_node(KEY);
  return cJSON_IsArray(l) ? l : NULL;
}
int hidden_entry(const cJSON *e, const char **type, const char **id, const char **name) {
  *type = js_str(e, "type", "");
  *name = js_str(e, "name", "");
  *id = cJSON_IsString(e) ? e->valuestring : js_str(e, "id", "");
  return **id != 0;
}
/* the table, made again when the store changed */
static void load(void) {
  static int read;
  static unsigned serial;
  if (read && serial == store_serial())
    return;
  read = 1;
  serial = store_serial();
  const cJSON *l = hidden_list(), *e;
  int n = 0, bare = 0, keys = cJSON_GetArraySize(store_node(KEY_TMDB));
  unsigned long long *t = malloc(sizeof *t * (size_t)(cJSON_GetArraySize(l) + 1));
  if (!t)
    return;
  cJSON_ArrayForEach(e, l) {
    const char *type, *id, *name;
    if (!hidden_entry(e, &type, &id, &name))
      continue;
    t[n++] = title_hash(type, id);
    bare += cJSON_IsString(e);
  }
  qsort(t, (size_t)n, sizeof *t, cmp_hash);
  int all = n - bare + (bare > keys ? bare : keys); /* (an older build kept most of its titles in both) */
  if (n != ntab || all != total || (n && memcmp(t, tab, sizeof *t * (size_t)n)))
    version++;
  free(tab);
  tab = t;
  ntab = n;
  total = all;
}
int hidden_has(const char *type, const char *id) {
  load();
  if (!ntab || !id || !*id)
    return 0;
  unsigned long long h = title_hash(type, id);
  return bsearch(&h, tab, (size_t)ntab, sizeof h, cmp_hash) != NULL;
}
int hidden_count(void) {
  load();
  return total;
}
unsigned hidden_version(void) {
  load();
  return version;
}
int hidden_filter(ItemList *l) {
  load();
  if (!ntab || !l)
    return 0;
  int k = 0, n = l->n;
  for (int i = 0; i < n; i++) {
    if (hidden_has(l->items[i].type, l->items[i].id))
      continue;
    if (k != i)
      l->items[k] = l->items[i];
    k++;
  }
  l->n = k;
  return n - k;
}
int hidden_drop(ItemList *l, const Item *it) {
  for (int i = 0; i < l->n; i++) {
    if (strcmp(l->items[i].id, it->id) || (!by_itself(it->id) && strcmp(l->items[i].type, it->type)))
      continue;
    l->n--;
    memmove(&l->items[i], &l->items[i + 1], sizeof *l->items * (size_t)(l->n - i));
    return i;
  }
  return -1;
}
void hidden_add(const Item *it) {
  if (!it->id[0] || hidden_has(it->type, it->id))
    return;
  cJSON *l = store_branch(KEY, 1), *o = l ? cJSON_CreateObject() : NULL;
  if (!o)
    return;
  if (!cJSON_AddStringToObject(o, "id", it->id) || !cJSON_AddStringToObject(o, "type", it->type) ||
      !cJSON_AddStringToObject(o, "name", it->name) || !cJSON_AddItemToArray(l, o)) {
    cJSON_Delete(o);
    return;
  }
  store_set_node(KEY, l);
}
int hidden_remove(const char *type, const char *id) {
  if (!hidden_has(type, id))
    return 0;
  cJSON *l = store_node(KEY), *e = l->child;
  unsigned long long h = title_hash(type, id);
  while (e) {
    const char *t, *i, *name;
    cJSON *next = e->next;
    if (hidden_entry(e, &t, &i, &name) && title_hash(t, i) == h)
      cJSON_Delete(cJSON_DetachItemViaPointer(l, e));
    e = next;
  }
  store_set_node(KEY, l);
  return 1;
}
void hidden_clear(void) {
  store_remove(KEY);
  store_remove(KEY_TMDB);
}

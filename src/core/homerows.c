#include "core/homerows.h"
#include "core/json.h"
#include <stdio.h>
#include <string.h>

#define ORDER_MAX 256 /* places kept: those of addons long gone do not pile up */
void homerow_id(const char *path, char *out) {
  unsigned h = 5381;
  for (const char *p = path; *p; p++)
    h = h * 33 + (unsigned char)*p;
  snprintf(out, HOMEROW_ID, "%08x", h);
}
int homerows_has(const cJSON *node, const char *list, const char *id) {
  const cJSON *it;
  int i = 0;
  cJSON_ArrayForEach(it, js_arr(node, list)) {
    if (cJSON_IsString(it) && !strcmp(it->valuestring, id))
      return i;
    i++;
  }
  return -1;
}
const char *homerows_addon(const cJSON *node) {
  return js_str(node, "addon", "");
}
static cJSON *copy_of(const cJSON *node) {
  return cJSON_IsObject(node) ? cJSON_Duplicate(node, 1) : cJSON_CreateObject();
}
/* key's value in o becomes v (NULL: none); o, or NULL (freed) when there was no memory */
static cJSON *put(cJSON *o, const char *key, cJSON *v) {
  cJSON_DeleteItemFromObjectCaseSensitive(o, key);
  if (v && !cJSON_AddItemToObject(o, key, v)) {
    cJSON_Delete(v);
    cJSON_Delete(o);
    return NULL;
  }
  return o;
}
cJSON *homerows_with_hidden(const cJSON *node, const char *id, int hide) {
  cJSON *o = copy_of(node), *l = cJSON_CreateArray();
  const cJSON *it;
  int ok = o && l;
  cJSON_ArrayForEach(it, js_arr(node, "hide")) {
    if (ok && cJSON_IsString(it) && strcmp(it->valuestring, id))
      ok = cJSON_AddItemToArray(l, cJSON_CreateString(it->valuestring));
  }
  if (ok && hide)
    ok = cJSON_AddItemToArray(l, cJSON_CreateString(id));
  if (!ok) {
    cJSON_Delete(o);
    cJSON_Delete(l);
    return NULL;
  }
  return put(o, "hide", l);
}
static int among(const char *const *ids, int n, const char *id) {
  while (n > 0 && strcmp(ids[n - 1], id))
    n--;
  return n > 0;
}
cJSON *homerows_with_order(const cJSON *node, const char *const *ids, int n) {
  cJSON *o = copy_of(node), *l = cJSON_CreateArray();
  const cJSON *it;
  int ok = o && l, at = 0, len = 0;
  cJSON_ArrayForEach(it, js_arr(n > 0 ? node : NULL, "order")) {
    if (!ok || !cJSON_IsString(it) || ++len > ORDER_MAX)
      break;
    const char *id = it->valuestring;
    if (among(ids, n, id)) { /* (one of these: its place goes to the next of them) */
      if (at == n)
        continue;
      id = ids[at++];
    }
    ok = cJSON_AddItemToArray(l, cJSON_CreateString(id));
  }
  for (; ok && at < n; at++)
    ok = cJSON_AddItemToArray(l, cJSON_CreateString(ids[at]));
  if (!ok) {
    cJSON_Delete(o);
    cJSON_Delete(l);
    return NULL;
  }
  if (!n) {
    cJSON_Delete(l);
    l = NULL;
  }
  return put(o, "order", l);
}
cJSON *homerows_with_addon(const cJSON *node, const char *addon) {
  cJSON *o = copy_of(node), *v = *addon ? cJSON_CreateString(addon) : NULL;
  if (!o || (*addon && !v)) {
    cJSON_Delete(o);
    cJSON_Delete(v);
    return NULL;
  }
  return put(o, "addon", v);
}
cJSON *homerows_with_own(const cJSON *node, int own) {
  cJSON *o = copy_of(node), *v = cJSON_CreateBool(own);
  if (!o || !v) {
    cJSON_Delete(o);
    cJSON_Delete(v);
    return NULL;
  }
  return put(o, "own", v);
}

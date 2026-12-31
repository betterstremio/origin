#include "core/ownart.h"
#include "core/json.h"
#include "core/store.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ID_MAX 24
static const char *const FIELD[ART_KINDS] = { "p", "b", "l" };

static int id_ok(const char *id) { /* tt0137523, tmdb:550 */
  const char *p = id;
  if (p && !strncmp(p, "tt", 2))
    p += 2;
  else if (p && !strncmp(p, "tmdb:", 5))
    p += 5;
  else
    return 0;
  size_t n = strspn(p, "0123456789");
  return n > 0 && !p[n] && strlen(id) < ID_MAX;
}
int ownart_can(const char *type, const char *id) {
  return type && (!strcmp(type, "movie") || !strcmp(type, "series")) && id_ok(id);
}
static int path_ok(const char *p) {
  if (!p || *p != '/' || strlen(p) >= OWNART_PATH)
    return 0;
  size_t n = 1;
  while (isalnum((unsigned char)p[n]) || p[n] == '_' || p[n] == '-')
    n++;
  return n > 1 && (!strcmp(p + n, ".jpg") || !strcmp(p + n, ".png"));
}
int ownart_address(const char *path, const char *size, char *out, size_t cap) {
  int n = path_ok(path) ? snprintf(out, cap, "https://image.tmdb.org/t/p/%s%s", size, path) : 0;
  if (n > 0 && (size_t)n < cap)
    return 1;
  if (cap)
    out[0] = 0;
  return 0;
}

/* ---- TMDB's answer ---- */
static int group_of(int kind, const char *l, const char *lang) {
  int g = !strncmp(l, lang, 2) ? 0 : !strcmp(l, "en") ? 1 : !*l ? 2 : 3;
  return kind == ART_BG ? (g == 2 ? 0 : g < 2 ? g + 1 : 3) : g;
}
int ownart_parse(const cJSON *images, int kind, const char *lang, OwnPic *out, int max) {
  static const char *const LIST[ART_KINDS] = { "posters", "backdrops", "logos" };
  const cJSON *all = js_arr(images, LIST[kind]), *x;
  int n = 0;
  for (int g = 0; g < 4; g++)
    cJSON_ArrayForEach(x, all) {
      const char *p = js_str(x, "file_path", ""), *l = js_str(x, "iso_639_1", "");
      if (!strcmp(l, "xx"))
        l = ""; /* (TMDB's other way to say "no language") */
      if (n >= max)
        return n;
      if (group_of(kind, l, lang) != g || !path_ok(p))
        continue;
      int seen = 0;
      for (int i = 0; i < n && !seen; i++)
        seen = !strcmp(out[i].path, p);
      if (seen)
        continue;
      snprintf(out[n].path, sizeof out[n].path, "%s", p);
      snprintf(out[n].lang, sizeof out[n].lang, "%s", l);
      n++;
    }
  return n;
}

/* ---- what was chosen: the store's branch, read into a sorted list when the store moved. Every card asks for its
   picture each frame, most of them for a title nobody chose anything for ---- */
typedef struct {
  char id[ID_MAX];
  char path[ART_KINDS][OWNART_PATH];
  char url[ART_KINDS][OWNART_PATH + 40];
} Own;
static Own own[OWNART_MAX];
static int nown, held;
static unsigned version = 1, seenSerial = ~0u, seenSum;
static int by_id(const void *a, const void *b) {
  return strcmp(((const Own *)a)->id, ((const Own *)b)->id);
}
static unsigned sum(unsigned h, const char *s) {
  for (; *s; s++)
    h = (h ^ (unsigned char)*s) * 16777619u;
  return (h ^ 0x1f) * 16777619u;
}
static void refresh(void) {
  unsigned s = store_serial();
  if (s == seenSerial)
    return;
  seenSerial = s;
  const cJSON *root = store_node(OWNART_KEY), *x;
  if (!cJSON_IsObject(root))
    root = NULL;
  static const char *const SIZE[ART_KINDS] = { "w500", "w1280", "w500" }; /* (sb_*_of change it to what is drawn) */
  unsigned h = 2166136261u;
  nown = 0;
  cJSON_ArrayForEach(x, root) {
    if (nown == OWNART_MAX || !id_ok(x->string))
      continue;
    Own *o = &own[nown++];
    snprintf(o->id, sizeof o->id, "%s", x->string);
    h = sum(h, o->id);
    for (int k = 0; k < ART_KINDS; k++) {
      const char *p = js_str(x, FIELD[k], "");
      ownart_address(p, SIZE[k], o->url[k], sizeof o->url[k]);
      snprintf(o->path[k], sizeof o->path[k], "%s", o->url[k][0] ? p : "");
      h = sum(h, o->path[k]);
    }
  }
  if (nown > 1)
    qsort(own, (size_t)nown, sizeof *own, by_id);
  if (h != seenSum) {
    seenSum = h;
    version++;
  }
}
static const Own *find(const char *id) {
  refresh();
  if (!nown || held || !id || strlen(id) >= ID_MAX)
    return NULL;
  Own k;
  snprintf(k.id, sizeof k.id, "%s", id);
  return bsearch(&k, own, (size_t)nown, sizeof *own, by_id);
}
const char *ownart_path(const char *id, int kind) {
  const Own *o = find(id);
  return o && o->path[kind][0] ? o->path[kind] : NULL;
}
const char *ownart_url(const char *id, int kind) {
  const Own *o = find(id);
  return o && o->url[kind][0] ? o->url[kind] : NULL;
}
unsigned ownart_version(void) {
  refresh();
  return version;
}
void ownart_hold(int on) {
  held = on;
}
int ownart_set(const char *id, int kind, const char *path) {
  if (!id_ok(id) || (path && !path_ok(path)))
    return 0;
  if (!path && !cJSON_GetObjectItemCaseSensitive(store_node(OWNART_KEY), id))
    return 1;
  cJSON *root = store_branch(OWNART_KEY, 0);
  if (!root)
    return 0;
  cJSON *was = cJSON_GetObjectItemCaseSensitive(root, id), *e = cJSON_CreateObject();
  int ok = e != NULL, kept = 0;
  for (int k = 0; k < ART_KINDS && ok; k++) {
    const char *p = k == kind ? path : js_str(was, FIELD[k], NULL);
    if (!path_ok(p))
      continue;
    ok = cJSON_AddStringToObject(e, FIELD[k], p) != NULL;
    kept++;
  }
  if (ok && kept)
    ok = cJSON_AddItemToObject(root, id, e); /* (after the old one, which goes next: a failure loses nothing) */
  if (!ok || !kept)
    cJSON_Delete(e);
  if (!ok)
    return 0;
  if (was)
    cJSON_Delete(cJSON_DetachItemViaPointer(root, was));
  while (cJSON_GetArraySize(root) > OWNART_MAX)
    cJSON_DeleteItemFromArray(root, 0);
  return store_set_node(OWNART_KEY, root);
}

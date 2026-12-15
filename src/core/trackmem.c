#include "core/trackmem.h"
#include "core/subs.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

int tm_key(const char *type, const char *id, char *out, size_t cap) {
  if (out && cap)
    out[0] = 0;
  if (!type || !id || !*id || !out || cap < 2)
    return 0;
  if (strcmp(type, "series") && strcmp(type, "anime"))
    return 0;
  size_t n = strcspn(id, ":");
  if (n == 0 || n >= cap || n > 40)
    return 0;
  memcpy(out, id, n);
  out[n] = 0;
  return 1;
}
static void cp(char *d, size_t cap, const char *s) {
  snprintf(d, cap, "%s", s ? s : "");
}
static const char *str_at(const cJSON *a, int i) {
  const cJSON *x = cJSON_GetArrayItem(a, i);
  return cJSON_IsString(x) ? x->valuestring : "";
}
static int num_at(const cJSON *a, int i) {
  const cJSON *x = cJSON_GetArrayItem(a, i);
  return cJSON_IsNumber(x) ? (int)x->valuedouble : 0;
}
/* the series' entry, detached (or a new one), so that putting it back makes it the newest; the oldest goes when there
   are too many */
static cJSON *take(cJSON *root, const char *key) {
  cJSON *e = cJSON_DetachItemFromObjectCaseSensitive(root, key);
  return cJSON_IsObject(e) ? e : (cJSON_Delete(e), cJSON_CreateObject());
}
static void give(cJSON *root, const char *key, cJSON *e) {
  if (!cJSON_GetArraySize(e)) {
    cJSON_Delete(e);
    return;
  }
  cJSON_AddItemToObject(root, key, e);
  while (cJSON_GetArraySize(root) > TM_MAX)
    cJSON_DeleteItemFromArray(root, 0);
}
/* the language as the app's canonical code ("pt-BR" gives "pob"); "" for none or "und" */
static void lang_of(const char *in, char out[8]) {
  out[0] = 0;
  if (!in || !*in || !strcasecmp(in, "und") || !strcasecmp(in, "mis") || !strcasecmp(in, "zxx"))
    return;
  char b[24];
  const char *c = subs_lang_canon(in, b, sizeof b);
  if (c && strlen(c) == 3)
    cp(out, 8, c);
}
/* a text cut to fit cap, never inside a UTF-8 letter (the end of a text cut by the caller is mended too) */
static void clip(char *d, size_t cap, const char *s) {
  cp(d, cap, s);
  size_t n = strlen(d), k = n;
  while (k && ((unsigned char)d[k - 1] & 0xc0) == 0x80)
    k--;
  if (k && (unsigned char)d[k - 1] >= 0xc0) {
    unsigned char c = (unsigned char)d[k - 1];
    size_t need = c >= 0xf0 ? 4 : c >= 0xe0 ? 3 : 2;
    if (n - (k - 1) < need)
      d[k - 1] = 0;
  }
}
void tm_put_audio(cJSON *root, const char *key, const char *lang, const char *label) {
  if (!cJSON_IsObject(root) || !key || !*key)
    return;
  char lg[8], lb[48];
  lang_of(lang, lg);
  clip(lb, sizeof lb, label);
  cJSON *e = take(root, key);
  cJSON_DeleteItemFromObjectCaseSensitive(e, "a");
  if (*lg) {
    cJSON *a = cJSON_CreateArray();
    cJSON_AddItemToArray(a, cJSON_CreateString(lg));
    cJSON_AddItemToArray(a, cJSON_CreateString(lb));
    cJSON_AddItemToObject(e, "a", a);
  }
  give(root, key, e);
}
int tm_get_audio(const cJSON *root, const char *key, TmPick *out) {
  const cJSON *e = cJSON_IsObject(root) && key ? cJSON_GetObjectItemCaseSensitive(root, key) : NULL;
  const cJSON *a = e ? cJSON_GetObjectItemCaseSensitive(e, "a") : NULL;
  if (!cJSON_IsArray(a) || !*str_at(a, 0))
    return 0;
  memset(out, 0, sizeof *out);
  cp(out->lang, sizeof out->lang, str_at(a, 0));
  cp(out->label, sizeof out->label, str_at(a, 1));
  return 1;
}
void tm_put_sub(cJSON *root, const char *key, const TmPick *p) {
  if (!cJSON_IsObject(root) || !key || !*key || !p)
    return;
  char lg[8], lb[48], ad[48];
  lang_of(p->lang, lg);
  clip(lb, sizeof lb, p->label);
  clip(ad, sizeof ad, p->addon);
  cJSON *e = take(root, key);
  cJSON_DeleteItemFromObjectCaseSensitive(e, "s");
  cJSON *s = cJSON_CreateArray();
  cJSON_AddItemToArray(s, cJSON_CreateNumber(p->kind));
  cJSON_AddItemToArray(s, cJSON_CreateString(p->kind == TM_SUB_OFF ? "" : lg));
  cJSON_AddItemToArray(s, cJSON_CreateString(p->kind == TM_SUB_OFF ? "" : lb));
  cJSON_AddItemToArray(s, cJSON_CreateString(p->kind == TM_SUB_ADDON ? ad : ""));
  cJSON_AddItemToArray(s, cJSON_CreateNumber(p->forced ? 1 : 0));
  cJSON_AddItemToObject(e, "s", s);
  give(root, key, e);
}
int tm_get_sub(const cJSON *root, const char *key, TmPick *out) {
  const cJSON *e = cJSON_IsObject(root) && key ? cJSON_GetObjectItemCaseSensitive(root, key) : NULL;
  const cJSON *s = e ? cJSON_GetObjectItemCaseSensitive(e, "s") : NULL;
  if (!cJSON_IsArray(s) || cJSON_GetArraySize(s) < 5)
    return 0;
  int k = num_at(s, 0);
  if (k < TM_SUB_OFF || k > TM_SUB_ADDON)
    return 0;
  memset(out, 0, sizeof *out);
  out->kind = k;
  cp(out->lang, sizeof out->lang, str_at(s, 1));
  cp(out->label, sizeof out->label, str_at(s, 2));
  cp(out->addon, sizeof out->addon, str_at(s, 3));
  out->forced = num_at(s, 4);
  return 1;
}
static void norm(const char *s, char *out, size_t cap) {
  size_t k = 0;
  for (; s && *s && k + 1 < cap; s++)
    if (isalnum((unsigned char)*s) || (unsigned char)*s >= 0x80)
      out[k++] = (char)tolower((unsigned char)*s);
  out[k] = 0;
}
int tm_same_label(const char *a, const char *b) {
  char x[96], y[96];
  norm(a, x, sizeof x);
  norm(b, y, sizeof y);
  return x[0] && !strcmp(x, y);
}
int tm_pick(const TmPick *want, const TmCand *c, int n) {
  if (!want || want->kind == TM_SUB_OFF || (!want->lang[0] && !want->label[0]))
    return -1;
  int best = -1, bestSc = -1;
  for (int i = 0; i < n; i++) {
    char l[8];
    lang_of(c[i].lang, l);
    if (want->lang[0] ? !subs_lang_match(want->lang, l) : (l[0] || !tm_same_label(want->label, c[i].label)))
      continue;
    if (want->kind == TM_SUB_EMBEDDED && !!c[i].forced != !!want->forced)
      continue;
    if (want->kind == TM_SUB_ADDON && !tm_same_label(want->addon, c[i].addon))
      continue;
    int sc = tm_same_label(want->label, c[i].label) ? 2 : 1;
    if (sc > bestSc) {
      bestSc = sc;
      best = i;
    }
  }
  return best;
}

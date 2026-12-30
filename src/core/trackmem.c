#include "core/trackmem.h"
#include "core/subpick.h"
#include "core/subs.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

static void cp(char *d, size_t cap, const char *s) {
  snprintf(d, cap, "%s", s ? s : "");
}
static const char *str_at(const cJSON *a, int i) {
  const cJSON *x = cJSON_GetArrayItem(a, i);
  return cJSON_IsString(x) ? x->valuestring : "";
}
/* Replaces one member ("a": audio, "s": subtitle) of the series' entry, which becomes the newest; the oldest series
   goes when there are too many. Takes ownership of value; a NULL value clears the member. The new entry is built before
   the old one is let go: when it cannot be made, the old choices stay as they were */
static void save_member(cJSON *root, const char *key, const char *member, cJSON *value) {
  cJSON *old = cJSON_GetObjectItemCaseSensitive(root, key);
  cJSON *next = cJSON_IsObject(old) ? cJSON_Duplicate(old, 1) : cJSON_CreateObject();
  if (!next) {
    cJSON_Delete(value);
    return;
  }
  cJSON_DeleteItemFromObjectCaseSensitive(next, member);
  if (value && !cJSON_AddItemToObject(next, member, value)) {
    cJSON_Delete(value);
    cJSON_Delete(next);
    return;
  }
  if (!next->child) {
    cJSON_Delete(next); /* nothing left in it: the series is forgotten */
  } else if (!cJSON_AddItemToObject(root, key, next)) {
    cJSON_Delete(next);
    return;
  }
  cJSON_Delete(cJSON_DetachItemViaPointer(root, old)); /* (the new one went in last: it is the newest) */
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
static int num_at(const cJSON *a, int i, int max) {
  const cJSON *x = cJSON_GetArrayItem(a, i);
  return cJSON_IsNumber(x) && x->valuedouble >= 1 && x->valuedouble <= max ? x->valueint : 0;
}
void tm_put_audio(cJSON *root, const char *key, const TmCand *t) {
  if (!cJSON_IsObject(root) || !key || !*key || !t)
    return;
  char lg[8], lb[TM_LABEL_CAP], co[sizeof((TmPick *)0)->codec];
  lang_of(t->lang, lg);
  clip(lb, sizeof lb, t->label);
  clip(co, sizeof co, t->codec);
  const char *fields[] = { lg, lb, co };
  cJSON *a = *lg ? cJSON_CreateStringArray(fields, 3) : NULL;
  if (a && (!cJSON_AddItemToArray(a, cJSON_CreateNumber(t->channels)) ||
            !cJSON_AddItemToArray(a, cJSON_CreateNumber(t->place)))) {
    cJSON_Delete(a);
    return;
  }
  if (!*lg || a)
    save_member(root, key, "a", a);
}
int tm_get_audio(const cJSON *root, const char *key, TmPick *out) {
  const cJSON *e = cJSON_IsObject(root) && key ? cJSON_GetObjectItemCaseSensitive(root, key) : NULL;
  const cJSON *a = e ? cJSON_GetObjectItemCaseSensitive(e, "a") : NULL;
  if (!cJSON_IsArray(a) || !*str_at(a, 0))
    return 0;
  memset(out, 0, sizeof *out);
  out->kind = TM_AUDIO;
  cp(out->lang, sizeof out->lang, str_at(a, 0));
  cp(out->label, sizeof out->label, str_at(a, 1));
  cp(out->codec, sizeof out->codec, str_at(a, 2));
  out->channels = num_at(a, 3, 64);
  out->place = num_at(a, 4, 999);
  return 1;
}
void tm_put_sub(cJSON *root, const char *key, const TmPick *p) {
  if (!cJSON_IsObject(root) || !key || !*key || !p || p->kind < TM_SUB_OFF || p->kind > TM_SUB_ADDON)
    return;
  char lg[8], lb[sizeof p->label], ad[sizeof p->addon];
  lang_of(p->lang, lg);
  clip(lb, sizeof lb, p->label);
  clip(ad, sizeof ad, p->addon);
  cJSON *s = cJSON_CreateArray();
  if (!s)
    return;
  if (!cJSON_AddItemToArray(s, cJSON_CreateNumber(p->kind)) ||
      !cJSON_AddItemToArray(s, cJSON_CreateString(p->kind == TM_SUB_OFF ? "" : lg)) ||
      !cJSON_AddItemToArray(s, cJSON_CreateString(p->kind == TM_SUB_OFF ? "" : lb)) ||
      !cJSON_AddItemToArray(s, cJSON_CreateString(p->kind == TM_SUB_ADDON ? ad : "")) ||
      !cJSON_AddItemToArray(s, cJSON_CreateNumber(p->forced ? 1 : 0)) ||
      !cJSON_AddItemToArray(s, cJSON_CreateNumber(p->kind == TM_SUB_EMBEDDED ? p->place : 0))) {
    cJSON_Delete(s);
    return;
  }
  save_member(root, key, "s", s);
}
int tm_get_sub(const cJSON *root, const char *key, TmPick *out) {
  const cJSON *e = cJSON_IsObject(root) && key ? cJSON_GetObjectItemCaseSensitive(root, key) : NULL;
  const cJSON *s = e ? cJSON_GetObjectItemCaseSensitive(e, "s") : NULL;
  if (!cJSON_IsArray(s) || cJSON_GetArraySize(s) < 5)
    return 0;
  const cJSON *kind = cJSON_GetArrayItem(s, 0), *forced = cJSON_GetArrayItem(s, 4);
  if (!cJSON_IsNumber(kind) || kind->valuedouble != kind->valueint || kind->valueint < TM_SUB_OFF ||
      kind->valueint > TM_SUB_ADDON || !cJSON_IsNumber(forced) ||
      (forced->valuedouble != 0 && forced->valuedouble != 1))
    return 0; /* (a damaged entry: the automatic choice, not "Off") */
  memset(out, 0, sizeof *out);
  out->kind = (TmKind)kind->valueint;
  cp(out->lang, sizeof out->lang, str_at(s, 1));
  cp(out->label, sizeof out->label, str_at(s, 2));
  cp(out->addon, sizeof out->addon, str_at(s, 3));
  out->forced = forced->valueint;
  out->place = num_at(s, 5, 999);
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
  char x[TM_LABEL_CAP], y[sizeof x];
  norm(a, x, sizeof x);
  norm(b, y, sizeof y);
  return x[0] && !strcmp(x, y);
}
/* what a track's label says it is: bits */
enum { IS_COMMENT = 1, IS_PARTIAL = 2, IS_SDH = 4 };
static int says_cc(const char *name) { /* closed captions: the letters alone, "English [CC]" */
  for (const char *c = name; (c = strstr(c, "CC")); c += 2)
    if ((c == name || !isalnum((unsigned char)c[-1])) && !isalnum((unsigned char)c[2]))
      return 1;
  return 0;
}
static int kind_of(const char *label, int forced, int subtitle) {
  VidTrack t = { .forced = forced };
  cp(t.name, sizeof t.name, label);
  if (track_is_comment(t.name))
    return IS_COMMENT;
  if (!subtitle)
    return 0;
  static const char *const deaf[] = { "sdh",          "hearing", "impaired",   "sourds",          "malentendant",
                                      "sordos",       "surdos",  "non udenti", "geh\xc3\xb6rlos", "h\xc3\xb6rgesch",
                                      "slechthorend", 0 };
  return (track_is_partial(&t) ? IS_PARTIAL : 0) | (track_named(t.name, deaf) || says_cc(t.name) ? IS_SDH : 0);
}
static int word_at(const char *p, const char *start) {
  if (p > start && (isalpha((unsigned char)p[-1]) || (unsigned char)p[-1] >= 0x80))
    return 0; /* (inside one) */
  int n = 0;
  while (isalpha((unsigned char)p[n]) || (unsigned char)p[n] >= 0x80)
    n++;
  return n;
}
/* how many words of one label are in the other too (up to 8). Of three letters or more; numbers are no words */
static int words_shared(const char *a, const char *b) {
  int shared = 0;
  for (const char *p = a ? a : ""; *p && shared < 8; p++) {
    int n = word_at(p, a);
    if (n < 3)
      continue;
    for (const char *q = b ? b : ""; *q; q++)
      if (word_at(q, b) == n && !strncasecmp(p, q, (size_t)n)) {
        shared++;
        break;
      }
    p += n - 1;
  }
  return shared;
}
int tm_match_score(const TmPick *want, const TmCand *candidate) {
  if (!want || !candidate || want->kind == TM_SUB_OFF)
    return 0;
  char lang[8];
  lang_of(candidate->lang, lang);
  int same = tm_same_label(want->label, candidate->label);
  if (want->lang[0] ? !subs_lang_match(want->lang, lang) : (lang[0] || !same))
    return 0;
  int subtitle = want->kind == TM_SUB_EMBEDDED, score = 1;
  if (want->kind != TM_SUB_ADDON) { /* (an add-on's label is often a file's name: its words mean nothing here) */
    int is = kind_of(want->label, want->forced, subtitle), it = kind_of(candidate->label, candidate->forced, subtitle);
    if ((it & ~is & IS_COMMENT) || ((is ^ it) & IS_PARTIAL))
      return 0;
    if (is & ~it & IS_COMMENT)
      return 1; /* (no commentary in this episode: its language at least) */
    score += 128 * !((is ^ it) & IS_SDH) + 4 * (want->channels && want->channels == candidate->channels) +
             2 * (want->codec[0] && candidate->codec && !strcasecmp(want->codec, candidate->codec)) +
             (want->place && want->place == candidate->place);
  }
  if (want->kind == TM_SUB_ADDON && (!want->addon[0] || !candidate->addon || strcmp(want->addon, candidate->addon)))
    return 0;
  return score + 1024 * same + (want->kind == TM_SUB_ADDON ? 0 : 8 * words_shared(want->label, candidate->label));
}
int tm_pick(const TmPick *want, const TmCand *c, int n) {
  int best = -1, bestSc = 0;
  for (int i = 0; i < n; i++) {
    int sc = tm_match_score(want, &c[i]);
    if (sc > bestSc) {
      bestSc = sc;
      best = i;
    }
  }
  return best;
}

/* the per-series track memory (core/trackmem.c): what is kept, how it is matched, and its bound */
#include "core/trackmem.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static TmPick sub(int kind, const char *lang, const char *label, const char *addon, int forced) {
  TmPick p;
  memset(&p, 0, sizeof p);
  p.kind = kind;
  snprintf(p.lang, sizeof p.lang, "%s", lang);
  snprintf(p.label, sizeof p.label, "%s", label);
  snprintf(p.addon, sizeof p.addon, "%s", addon);
  p.forced = forced;
  return p;
}
int main(void) {
  char k[64];
  assert(tm_key("series", "tt0903747:1:2", k, sizeof k) && !strcmp(k, "tt0903747"));
  assert(tm_key("anime", "kitsu:1376", k, sizeof k) && !strcmp(k, "kitsu"));
  assert(!tm_key("movie", "tt0111161", k, sizeof k) && !tm_key("other", "tt1", k, sizeof k));
  assert(!tm_key("series", "", k, sizeof k) && !tm_key("series", NULL, k, sizeof k) &&
         !tm_key(NULL, "tt1", k, sizeof k));
  assert(!tm_key("series", "tt0903747", k, 5)); /* does not fit */

  cJSON *root = cJSON_CreateObject();
  TmPick g;
  assert(!tm_get_audio(root, "tt1", &g) && !tm_get_sub(root, "tt1", &g));

  /* audio and subtitles are kept apart: one does not touch the other */
  tm_put_audio(root, "tt1", "ja", "Japanese 5.1");
  assert(tm_get_audio(root, "tt1", &g) && !strcmp(g.lang, "jpn") && !strcmp(g.label, "Japanese 5.1"));
  assert(!tm_get_sub(root, "tt1", &g));
  tm_put_sub(root, "tt1", &(TmPick){ .kind = TM_SUB_OFF });
  assert(tm_get_sub(root, "tt1", &g) && g.kind == TM_SUB_OFF); /* "Off" is a choice */
  assert(tm_get_audio(root, "tt1", &g) && !strcmp(g.lang, "jpn"));
  TmPick a = sub(TM_SUB_ADDON, "pt-BR", "Full", "Subs Addon", 0);
  tm_put_sub(root, "tt1", &a);
  assert(tm_get_sub(root, "tt1", &g) && g.kind == TM_SUB_ADDON && !strcmp(g.lang, "pob") &&
         !strcmp(g.addon, "Subs Addon"));
  /* a language the app cannot match forgets the audio choice rather than keeping an old one */
  tm_put_audio(root, "tt1", "und", "Track 2");
  assert(!tm_get_audio(root, "tt1", &g) && tm_get_sub(root, "tt1", &g));
  tm_put_audio(root, "tt1", "", "");
  assert(!tm_get_audio(root, "tt1", &g));

  /* matching: language, then forced, add-on, label; never a number */
  TmCand emb[] = { { "eng", "English", NULL, 0 },
                   { "por", "Portuguese", NULL, 0 },
                   { "pob", "Brazilian forced", NULL, 1 },
                   { "pob", "Brazilian", NULL, 0 },
                   { "pob", "Brazilian SDH", NULL, 0 } };
  TmPick e = sub(TM_SUB_EMBEDDED, "pob", "Brazilian SDH", "", 0);
  assert(tm_pick(&e, emb, 5) == 4); /* the same label wins among the same language */
  e = sub(TM_SUB_EMBEDDED, "pob", "Other name", "", 0);
  assert(tm_pick(&e, emb, 5) == 3); /* none with that label: the first that matches, never the forced one */
  e = sub(TM_SUB_EMBEDDED, "pob", "x", "", 1);
  assert(tm_pick(&e, emb, 5) == 2); /* forced stays forced */
  e = sub(TM_SUB_EMBEDDED, "por", "Portuguese", "", 0);
  assert(tm_pick(&e, emb, 5) == 1); /* Portuguese (Portugal) is not Brazilian */
  e = sub(TM_SUB_EMBEDDED, "ger", "German", "", 0);
  assert(tm_pick(&e, emb, 5) == -1);
  assert(tm_pick(&(TmPick){ .kind = TM_SUB_OFF }, emb, 5) == -1);

  TmCand add[] = { { "pob", "", "OpenSubtitles", 0 },
                   { "pob", "Full", "Subs Addon", 0 },
                   { "eng", "Full", "Subs Addon", 0 },
                   { "pob", "SDH", "Subs Addon", 0 } };
  assert(tm_pick(&a, add, 4) == 1); /* the same add-on and language, the same label */
  a = sub(TM_SUB_ADDON, "pob", "", "subs addon", 0);
  assert(tm_pick(&a, add, 4) == 1); /* the add-on's name: case does not count */
  a = sub(TM_SUB_ADDON, "pob", "Full", "Another Addon", 0);
  assert(tm_pick(&a, add, 4) == -1); /* another add-on: not the same track */
  a = sub(TM_SUB_ADDON, "jpn", "Full", "Subs Addon", 0);
  assert(tm_pick(&a, add, 4) == -1);

  /* a track the file does not name a language for: by its label alone */
  TmCand un[] = { { "", "Commentary", NULL, 0 }, { "", "", NULL, 0 }, { "eng", "Commentary", NULL, 0 } };
  e = sub(TM_SUB_EMBEDDED, "", "Commentary", "", 0);
  assert(tm_pick(&e, un, 3) == 0);
  e = sub(TM_SUB_EMBEDDED, "", "", "", 0);
  assert(tm_pick(&e, un, 3) == -1);

  assert(tm_same_label("Full - SDH", "full sdh") && !tm_same_label("", "") && !tm_same_label("Full", "Forced"));

  /* the bound: at most TM_MAX series, the least recently chosen in dropped */
  cJSON_Delete(root);
  root = cJSON_CreateObject();
  for (int i = 0; i < TM_MAX + 40; i++) {
    snprintf(k, sizeof k, "tt%d", 1000 + i);
    tm_put_audio(root, k, "eng", "English");
    if (i == TM_MAX + 20)
      tm_put_audio(root, "tt1000", "spa", "Spanish"); /* chosen again: it is the newest */
  }
  assert(cJSON_GetArraySize(root) == TM_MAX);
  assert(tm_get_audio(root, "tt1000", &g) && !strcmp(g.lang, "spa"));
  assert(!tm_get_audio(root, "tt1001", &g) && tm_get_audio(root, "tt1189", &g));
  /* a long label is cut inside the limit, not inside a letter */
  char longName[200];
  memset(longName, 0, sizeof longName);
  for (int i = 0; i < 60; i++)
    strcat(longName, "\xc3\xa9");
  tm_put_sub(root, "tt1", &(TmPick){ .kind = TM_SUB_EMBEDDED, .lang = "eng" });
  TmPick lp = sub(TM_SUB_EMBEDDED, "eng", longName, "", 0);
  tm_put_sub(root, "tt1", &lp);
  assert(tm_get_sub(root, "tt1", &g) && strlen(g.label) < 48 && strlen(g.label) % 2 == 0);
  cJSON_Delete(root);
  puts("trackmem: ok");
  return 0;
}

/* the per-series track memory (core/trackmem.c): what is kept, how it is matched, and its bound */
#include "core/trackmem.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void put_audio(cJSON *root, const char *key, const char *lang, const char *label) {
  tm_put_audio(root, key, &(TmCand){ .lang = lang, .label = label });
}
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
  cJSON *root = cJSON_CreateObject();
  TmPick g;
  assert(!tm_get_audio(root, "tt1", &g) && !tm_get_sub(root, "tt1", &g));

  /* a series is told by its whole id: one catalog's shows do not share a memory */
  tm_put_sub(root, "kitsu:1376", &(TmPick){ .kind = TM_SUB_OFF });
  assert(tm_get_sub(root, "kitsu:1376", &g) && !tm_get_sub(root, "kitsu:123", &g) && !tm_get_sub(root, "kitsu", &g));
  put_audio(root, "kitsu:1377", "ja", "Japanese");
  assert(tm_get_audio(root, "kitsu:1377", &g) && !tm_get_audio(root, "kitsu:1376", &g));
  cJSON_Delete(root);
  root = cJSON_CreateObject();

  /* audio and subtitles are kept apart: one does not touch the other */
  put_audio(root, "tt1", "ja", "Japanese 5.1");
  assert(tm_get_audio(root, "tt1", &g) && !strcmp(g.lang, "jpn") && !strcmp(g.label, "Japanese 5.1"));
  assert(!tm_get_sub(root, "tt1", &g));
  /* the audio has its own kind, so that its label counts: two Japanese tracks, the 5.1 one is the kept one */
  assert(tm_get_audio(root, "tt1", &g) && g.kind == TM_AUDIO);
  TmCand audio[] = { { "jpn", "Japanese Stereo", NULL, 0 }, { "jpn", "Japanese 5.1", NULL, 0 } };
  assert(tm_pick(&g, audio, 2) == 1);
  assert(tm_match_score(&g, &audio[0]) >= 1 && tm_match_score(&g, &audio[1]) > tm_match_score(&g, &audio[0]));
  tm_put_sub(root, "tt1", &(TmPick){ .kind = TM_SUB_OFF });
  assert(tm_get_sub(root, "tt1", &g) && g.kind == TM_SUB_OFF); /* "Off" is a choice */
  assert(tm_get_audio(root, "tt1", &g) && !strcmp(g.lang, "jpn"));
  TmPick a = sub(TM_SUB_ADDON, "pt-BR", "Full", "Subs Addon", 0);
  tm_put_sub(root, "tt1", &a);
  assert(tm_get_sub(root, "tt1", &g) && g.kind == TM_SUB_ADDON && !strcmp(g.lang, "pob") &&
         !strcmp(g.addon, "Subs Addon"));
  /* a language the app cannot match forgets the audio choice rather than keeping an old one */
  put_audio(root, "tt1", "und", "Track 2");
  assert(!tm_get_audio(root, "tt1", &g) && tm_get_sub(root, "tt1", &g));
  put_audio(root, "tt1", "", "");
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

  /* an add-on is told by its identity (what the player keeps), not by the name it shows */
  TmCand add[] = { { "pob", "Full", "addon:2", 0 },
                   { "pob", "Full", "addon:1", 0 },
                   { "eng", "Full", "addon:1", 0 },
                   { "pob", "SDH", "addon:1", 0 } };
  a = sub(TM_SUB_ADDON, "pob", "Full", "addon:1", 0);
  assert(tm_pick(&a, add, 4) == 1); /* the same label and language from another add-on cannot win */
  a = sub(TM_SUB_ADDON, "pob", "", "addon:1", 0);
  assert(tm_pick(&a, add, 4) == 1);
  a = sub(TM_SUB_ADDON, "pob", "Full", "addon:3", 0);
  assert(tm_pick(&a, add, 4) == -1); /* another add-on: not the same track */
  a = sub(TM_SUB_ADDON, "pob", "Full", "", 0);
  assert(tm_pick(&a, add, 4) == -1); /* no add-on kept: nothing is the same */
  a = sub(TM_SUB_ADDON, "jpn", "Full", "addon:1", 0);
  assert(tm_pick(&a, add, 4) == -1);

  /* a track the file does not name a language for: by its label alone */
  TmCand un[] = { { "", "Commentary", NULL, 0 }, { "", "", NULL, 0 }, { "eng", "Commentary", NULL, 0 } };
  e = sub(TM_SUB_EMBEDDED, "", "Commentary", "", 0);
  assert(tm_pick(&e, un, 3) == 0);
  e = sub(TM_SUB_EMBEDDED, "", "", "", 0);
  assert(tm_pick(&e, un, 3) == -1);

  assert(tm_same_label("Full - SDH", "full sdh") && !tm_same_label("", "") && !tm_same_label("Full", "Forced"));

  /* two of one language: what else is known of the chosen one decides, in the order channels, codec, place */
  TmCand two[] = { { "eng", "", NULL, 0, "eac3", 6, 1 }, { "eng", "", NULL, 0, "aac", 2, 2 } };
  tm_put_audio(root, "tt2", &two[1]);
  assert(tm_get_audio(root, "tt2", &g) && g.channels == 2 && g.place == 2 && !strcmp(g.codec, "aac"));
  assert(tm_pick(&g, two, 2) == 1);
  TmCand turned[] = { two[1], two[0] };
  assert(tm_pick(&g, turned, 2) == 0); /* (found by its channels, though in the other place) */
  TmCand bare[] = { { "eng", "", NULL, 0, "", 0, 1 },
                    { "eng", "", NULL, 0, "", 0, 2 },
                    { "fre", "", NULL, 0, "", 0, 1 } };
  assert(tm_pick(&g, bare, 3) == 1);
  /* names that changed: the words they share */
  put_audio(root, "tt2", "spa", "Castellano");
  assert(tm_get_audio(root, "tt2", &g));
  TmCand es[] = { { "spa", "Latino 5.1", NULL, 0, "eac3", 6, 1 }, { "spa", "Castellano 5.1", NULL, 0, "eac3", 6, 2 } };
  assert(tm_pick(&g, es, 2) == 1);
  put_audio(root, "tt2", "spa", "Espa\xc3\xb1ol Castellano");
  assert(tm_get_audio(root, "tt2", &g));
  TmCand es2[] = { { "spa", "Espa\xc3\xb1ol (Latino)", NULL, 0 }, { "spa", "castellano", NULL, 0 } };
  es2[1].label = "Espa\xc3\xb1ol (Castellano) DTS";
  assert(tm_pick(&g, es2, 2) == 1);
  /* a commentary is not the sound that was chosen, nor the other way round */
  put_audio(root, "tt2", "eng", "English");
  assert(tm_get_audio(root, "tt2", &g));
  TmCand talk[] = { { "eng", "Commentary with the director", NULL, 0 }, { "eng", "English Stereo", NULL, 0 } };
  assert(tm_pick(&g, talk, 2) == 1 && tm_match_score(&g, &talk[0]) == 0);
  put_audio(root, "tt2", "eng", "Commentary");
  assert(tm_get_audio(root, "tt2", &g) && tm_pick(&g, talk, 2) == 0);
  /* the signs are not the dialogue; the subtitles for the hard of hearing only when there are no others */
  TmCand full[] = { { "eng", "Signs and Songs", NULL, 0, NULL, 0, 1 },
                    { "eng", "English SDH", NULL, 0, NULL, 0, 2 },
                    { "eng", "Full Subtitles", NULL, 0, NULL, 0, 3 } };
  e = sub(TM_SUB_EMBEDDED, "eng", "Dialogue", "", 0);
  assert(tm_pick(&e, full, 3) == 2 && tm_pick(&e, full, 2) == 1 && tm_pick(&e, full, 1) == -1);
  e = sub(TM_SUB_EMBEDDED, "eng", "Signs", "", 0);
  assert(tm_pick(&e, full, 3) == 0);
  TmCand flagged[] = { { "eng", "English", NULL, 0 }, { "eng", "", NULL, 1 } };
  assert(tm_pick(&e, flagged, 2) == 1); /* (told by its flag there, by its name here) */
  e = sub(TM_SUB_EMBEDDED, "eng", "", "", 0);
  e.place = 2;
  tm_put_sub(root, "tt2", &e);
  TmCand plain[] = { { "eng", "", NULL, 0, NULL, 0, 1 }, { "eng", "", NULL, 0, NULL, 0, 2 } };
  assert(tm_get_sub(root, "tt2", &g) && g.place == 2 && tm_pick(&g, plain, 2) == 1);
  assert(tm_match_score(&g, &plain[1]) < TM_SCORE_MAX);
  /* an entry of an older version ends sooner */
  cJSON *was = cJSON_Parse("{\"t1\":{\"a\":[\"eng\",\"English\"],\"s\":[1,\"eng\",\"\",\"\",0]}}");
  assert(tm_get_audio(was, "t1", &g) && !g.channels && !g.place && !g.codec[0] && tm_pick(&g, two, 2) == 0);
  assert(tm_get_sub(was, "t1", &g) && !g.place && tm_pick(&g, plain, 2) == 0);
  cJSON_Delete(was);

  /* an add-on names its subtitles by the files they are for: the first of its language, as it put them in order */
  e = sub(TM_SUB_ADDON, "eng", "Show.S01E01.BluRay.x264-AAA", "keep", 0);
  TmCand files[] = { { "eng", "Show.S01E02.WEB-DL.x264-BBB", "keep", 0 },
                     { "eng", "Show.S01E02.BluRay.x264-AAA", "keep", 0 } };
  assert(tm_pick(&e, files, 2) == 0);
  /* closed captions are for the hard of hearing too */
  e = sub(TM_SUB_EMBEDDED, "eng", "English", "", 0);
  TmCand captions[] = { { "eng", "English [CC]", NULL, 0 }, { "eng", "English (US)", NULL, 0 } };
  assert(tm_pick(&e, captions, 2) == 1);
  /* a commentary chosen, and an episode without one: its language */
  put_audio(root, "tt3", "eng", "Commentary with the director");
  TmCand none[] = { { "jpn", "Japanese", NULL, 0 }, { "eng", "English", NULL, 0 } };
  assert(tm_get_audio(root, "tt3", &g) && tm_pick(&g, none, 2) == 1);

  /* the bound: at most TM_MAX series, the least recently chosen in dropped */
  cJSON_Delete(root);
  root = cJSON_CreateObject();
  for (int i = 0; i < TM_MAX + 40; i++) {
    snprintf(k, sizeof k, "tt%d", 1000 + i);
    put_audio(root, k, "eng", "English");
    if (i == TM_MAX + 20)
      put_audio(root, "tt1000", "spa", "Spanish"); /* chosen again: it is the newest */
  }
  assert(cJSON_GetArraySize(root) == TM_MAX);
  assert(tm_get_audio(root, "tt1000", &g) && !strcmp(g.lang, "spa"));
  assert(!tm_get_audio(root, "tt1001", &g) && tm_get_audio(root, "tt1189", &g));
  /* a long label is kept whole up to its limit, and cut inside it not inside a letter */
  char longName[200];
  memset(longName, 0, sizeof longName);
  for (int i = 0; i < 60; i++)
    strcat(longName, "\xc3\xa9");
  tm_put_sub(root, "tt1", &(TmPick){ .kind = TM_SUB_EMBEDDED, .lang = "eng" });
  TmPick lp = sub(TM_SUB_EMBEDDED, "eng", longName, "", 0);
  tm_put_sub(root, "tt1", &lp);
  assert(tm_get_sub(root, "tt1", &g) && !strcmp(g.label, longName));
  const char *provider = "addon:0123456789abcdef0123456789abcdef";
  TmPick longPick = sub(TM_SUB_ADDON, "eng", longName, provider, 0);
  TmCand offered[] = { { "eng", "SDH", provider, 0 }, { "eng", longName, provider, 0 } };
  tm_put_sub(root, "tt1", &longPick);
  assert(tm_get_sub(root, "tt1", &g) && tm_pick(&g, offered, 2) == 1);
  char huge[400];
  memset(huge, 'x', sizeof huge - 1);
  huge[sizeof huge - 1] = 0;
  lp = sub(TM_SUB_EMBEDDED, "eng", huge, "", 0);
  tm_put_sub(root, "tt1", &lp);
  assert(tm_get_sub(root, "tt1", &g) && strlen(g.label) == TM_LABEL_CAP - 1);

  /* a damaged entry is no choice (and never "Off"); putting a choice keeps the other one */
  cJSON_Delete(root);
  root = cJSON_CreateObject();
  cJSON *bad = cJSON_Parse("{\"t1\":{\"s\":[\"x\",\"eng\",\"\",\"\",0]},\"t2\":{\"s\":[9,\"eng\",\"\",\"\",0]},"
                           "\"t3\":{\"s\":[1e300,\"eng\",\"\",\"\",0]},\"t4\":{\"s\":[1,\"eng\",\"\",\"\",5]},"
                           "\"t5\":{\"s\":[1.5,\"eng\",\"\",\"\",0]},\"t6\":{\"s\":[1,\"eng\",\"\",\"\",0]}}");
  assert(bad);
  for (int i = 1; i <= 5; i++) {
    snprintf(k, sizeof k, "t%d", i);
    assert(!tm_get_sub(bad, k, &g));
  }
  assert(tm_get_sub(bad, "t6", &g) && g.kind == TM_SUB_EMBEDDED);
  cJSON_Delete(bad);
  put_audio(root, "tt9", "eng", "English");
  tm_put_sub(root, "tt9", &(TmPick){ .kind = TM_SUB_OFF });
  put_audio(root, "tt9", "jpn", "Japanese");
  assert(tm_get_audio(root, "tt9", &g) && !strcmp(g.lang, "jpn") && tm_get_sub(root, "tt9", &g) &&
         cJSON_GetArraySize(root) == 1);
  cJSON_Delete(root);
  puts("trackmem: ok");
  return 0;
}

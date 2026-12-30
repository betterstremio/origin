#include "core/subpick.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
  VidTrack file = { .lang = "eng", .idx = 2 };
  VidTrack backend = { .lang = "en", .codec = "srt", .idx = 2 };
  assert(native_text_match(&file, &backend));
  backend.idx = 1;
  assert(!native_text_match(&file, &backend));
  backend.idx = 2;
  strcpy(backend.codec, "pgs");
  assert(!native_text_match(&file, &backend));
  backend.codec[0] = 0;
  strcpy(backend.lang, "es");
  assert(!native_text_match(&file, &backend));
  backend.lang[0] = 0;
  assert(native_text_match(&file, &backend));
  static const char *cases[][2] = {
    {"pob","pob"}, {"pt-BR","pob"}, {"pt_BR","pob"}, {"pt-br","pob"}, {"ptbr","pob"},
    {"Portuguese (Brazil)","pob"}, {"Portuguese (BR)","pob"}, {"Português (Brasil)","pob"},
    {"Brazilian","pob"}, {"Brazilian Portuguese","pob"}, {"por","por"}, {"pt","por"},
    {"pt-PT","por"}, {"Portuguese","por"}, {"Português","por"}, {"English","eng"},
    {"SPANISH","spa"}, {"hr","hrv"}, {"sr-Latn","srp"}, {"CY-GB","wel"}, {"mri","mao"}, {"French","fre"}, {"fra","fre"}, {"en-US","eng"},
    {"Make English subtitles","Make English subtitles"}, {"Unlisted_Name","Unlisted_Name"}
  };
  VidTrack tracks[] = { {.lang = "und-Latn", .name = "Por"}, {.lang = "pt-BR", .forced = 1},
                        {.name = "Brazilian Portuguese"}, {.lang = "eng", .name = "Por"} };
  assert(file_first_track(tracks, 3, "pob") == tracks + 2);
  assert(file_first_track(tracks, 2, "pob") == tracks + 1);
  assert(file_first_track(tracks, 1, "pob") == tracks);
  assert(!find_embedded_sub(tracks + 3, 1, "por"));
  /* Forced subtitles: only a forced track, in the sound's language (its name when it has none), never for "und" */
  VidTrack forced[] = { { .lang = "eng" },
                        { .lang = "spa", .forced = 1 },
                        { .lang = "und", .name = "English", .forced = 1 },
                        { .lang = "pt-PT", .forced = 1 } };
  assert(find_forced_sub(forced, 4, "en") == forced + 2);
  assert(find_forced_sub(forced, 4, "Spanish") == forced + 1);
  assert(find_forced_sub(forced, 4, "pob") == forced + 3);
  assert(!find_forced_sub(forced, 1, "eng"));
  assert(!find_forced_sub(forced, 4, "und") && !find_forced_sub(forced, 4, "") && !find_forced_sub(forced, 4, NULL));
  assert(!find_forced_sub(forced, 4, "fre"));
  char buf[64];
  for (size_t i = 0; i < sizeof cases/sizeof cases[0]; i++) {
    assert(!strcmp(subs_lang_canon(cases[i][0],buf,sizeof buf),cases[i][1]));
    assert(subs_lang_match(cases[i][0],cases[i][1]));
  }
  /* a track with no language: what its name says */
  static const char *const titled[][3] = {
    { "", "English", "eng" },
    { "und", "Russian", "rus" },
    { "und-x", "Japanese 5.1", "jpn" },
    { "", "ENG", "eng" },
    { "", "French (Canada)", "fre" },
    { "", "Portuguese (BR)", "pob" },
    { "ger", "English", "ger" },
    { "", "DTS 5.1", "" },
    { "", "Dub", "" },
    { "", "Track 2", "" },
    { "", "Commentary", "" },
    { "", "HE-AAC 2.0", "" },
    { "", "Hi-Res", "" },
    { "", "No dialogue", "" },
    { "", "ES 5.1", "" },
    { "", "es", "spa" },
    { "", "pt-BR", "pob" },
    /* as the makers of the files write them */
    { "und", "Castellano AC3 5.1", "spa" },
    { "und", "Español", "spa" },
    { "und", "ESPAÑOL (Latinoamérica)", "spa" },
    { "", "Latino 5.1", "spa" },
    { "", "Audio Castellano", "spa" },
    { "", "AC3 5.1 Inglés", "eng" },
    { "", "Subtítulos en español", "spa" },
    { "", "ESP", "spa" },
    { "", "Français (VFF)", "fre" },
    { "", "Französisch", "fre" },
    { "", "Русский", "rus" },
    { "", "Català", "cat" },
    { "eng", "Castellano", "eng" },
    { "", "Especial", "" },
    { "", "Casting", "" },
    { "", "Cast", "spa" },
    { "", "Cast 5.1", "spa" },
    { "", "Cast (AC3)", "spa" },
    { "", "Cast - DTS 5.1", "spa" },
    { "", "Cast & Crew Commentary", "" },
    { "", "Cast Commentary", "" },
    { "", "Cast and crew", "" },
    { "", "AC3 5.1 English", "eng" },
    { "", "DTS-HD MA 5.1 - French", "fre" },
    { "", "Cast E-AC3 5.1", "spa" },
    { "", "Cast Stereo", "spa" },
    { "", "Cast Atmos", "spa" },
    { "", "5.1 English", "eng" },
    { "", "Stereo English", "eng" },
    { "", "E-AC-3 English", "eng" },
    { "", "English Commentary", "eng" },
    { "", "The English Theme", "" },
    { "", "Monologue in English", "" },
    { "", "", "" },
  };
  for (size_t i = 0; i < sizeof titled / sizeof *titled; i++)
    if (strcmp(subs_track_lang(titled[i][0], titled[i][1]), titled[i][2])) {
      printf("FAILED: %s: %s\n", titled[i][1], subs_track_lang(titled[i][0], titled[i][1]));
      return 1;
    }
  assert(!*subs_track_lang(NULL, NULL));
  /* a choice by the app: a commentary is not the film in the language its name says, unless the file says so itself */
  static const char *const aside[] = { "English Commentary",    "AC3 2.0 Commentary by English Director",
                                       "Español (Comentarios)", "English - Audio Description",
                                       "Русский (Комментарий)", "Deutsch Audiodeskription" };
  for (size_t i = 0; i < sizeof aside / sizeof *aside; i++)
    assert(!*subs_track_said("und", aside[i]) && !*subs_track_said(NULL, aside[i]));
  assert(!strcmp(subs_track_said("eng", "Commentary"), "eng") && !strcmp(subs_track_said("", "English 5.1"), "eng"));
  assert(!*subs_track_said(NULL, NULL) && !*subs_track_said("", "Track 2"));
  const char *first = subs_track_lang("", "English"); /* (kept while another is asked about) */
  assert(!strcmp(subs_track_lang("", "Deutsch"), "ger") && !strcmp(first, "eng"));
  assert(subs_lang_match("Español", "spa") && subs_lang_match("spa", "castellano"));
  assert(!subs_lang_match("pt-BR","por"));
  assert(!subs_lang_match("pt-PT","pob"));
  assert(subs_lang_match("pt-PT",subs_lang_fallback("pob")));
  assert(subs_lang_match("pt_BR",subs_lang_fallback("por")));
  assert(subs_lang_match("Por", subs_lang_fallback("pob")));
  assert(subs_lang_match("Brazilian Portuguese", subs_lang_fallback("por")));
  assert(!subs_lang_fallback("eng"));
  assert(!subs_lang_match("Make English subtitles","eng"));
  assert(!subs_lang_match("Translate to Portuguese","pob"));
  assert(!subs_lang_match(NULL,"eng"));
  assert(!subs_lang_match("",""));
  assert(!strcmp(subs_sub_name("pt-BR"),"Portuguese (BR)"));
  assert(!strcmp(subs_lang_name("pt-PT"),"Portuguese"));
  assert(!strcmp(subs_sub_name("spl"),"Spanish (LA)"));
  assert(!strcmp(subs_lang_name("sh"), "Serbo-Croatian"));
  assert(!strcmp(subs_lang_name("spl"), "Selepet"));
  assert(!strcmp(subs_lang_name("hr"), "Croatian"));
  assert(!strcmp(subs_lang_name("sr"), "Serbian"));
  assert(!strcmp(subs_lang_iso2("spa"), "es") && !strcmp(subs_lang_iso2("es-ES"), "es"));
  assert(!strcmp(subs_lang_iso2("pob"), "pt") && !strcmp(subs_lang_iso2("ukr"), "uk"));
  assert(!strcmp(subs_lang_iso2("chi"), "zh") && !strcmp(subs_lang_iso2("zho"), "zh"));
  assert(!subs_lang_iso2("zxx") && !subs_lang_iso2("") && !subs_lang_iso2(NULL));
  assert(subs_lang_count() > 7000);
  for (int i = 0; i < subs_lang_count(); i++) {
    const char *name;
    const char *code = subs_lang_option(i, &name);
    assert(*name && (strlen(code) == 2 || strlen(code) == 3));
    assert(!strcmp(subs_lang_canon(code, buf, sizeof buf), code));
  }
  puts("Subtitle language tests passed");
  return 0;
}

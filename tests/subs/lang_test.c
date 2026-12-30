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
  assert(file_first_track(tracks, 3, "pob", SDH_ANY) == tracks + 2);
  assert(file_first_track(tracks, 2, "pob", SDH_ANY) == tracks + 1);
  assert(file_first_track(tracks, 1, "pob", SDH_ANY) == tracks);
  assert(!find_embedded_sub(tracks + 3, 1, "por", SDH_ANY));
  /* for the hard of hearing: by the file's mark or by the name, HI not being Hindi's own code */
  assert(sub_name_sdh("English (SDH)", "eng") && sub_name_sdh("English [CC]", "eng") && sub_name_sdh("HI", "eng"));
  assert(sub_name_sdh("Fran\xc3\xa7"
                      "ais (malentendants)",
                      "fre") &&
         sub_name_sdh("Hearing Impaired", "") && sub_name_sdh("Film.2024.en.hi.sdh.srt", "eng"));
  assert(!sub_name_sdh("HI", "hin") && !sub_name_sdh("English", "eng") && !sub_name_sdh("Accent", "eng") &&
         !sub_name_sdh("HIGH quality", "eng") && !sub_name_sdh("", ""));
  VidTrack sdh[] = { { .lang = "eng", .forced = 1 }, { .lang = "eng", .name = "SDH" }, { .lang = "eng" },
                     { .lang = "eng", .sdh = 1 },    { .lang = "spa", .sdh = 1 },      { .lang = "fre", .forced = 1 },
                     { .lang = "fre", .sdh = 1 } };
  assert(find_embedded_sub(sdh, 7, "eng", SDH_ANY) == sdh + 1);
  assert(find_embedded_sub(sdh, 7, "eng", SDH_AVOID) == sdh + 2);
  assert(find_embedded_sub(sdh + 2, 5, "eng", SDH_PREFER) == sdh + 3);
  assert(find_embedded_sub(sdh, 7, "spa", SDH_AVOID) == sdh + 4); /* the only one: better than none */
  assert(find_embedded_sub(sdh, 7, "fre", SDH_AVOID) == sdh + 6); /* and than the forced lines alone */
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

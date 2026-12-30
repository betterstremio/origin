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
  assert(file_first_track(tracks, 3, "pob", 0) == tracks + 2);
  assert(file_first_track(tracks, 2, "pob", 0) == tracks + 1);
  assert(file_first_track(tracks, 1, "pob", 0) == tracks);
  assert(!find_embedded_sub(tracks + 3, 1, "por", 0));
  /* Forced subtitles: only a forced track, in the sound's language (its name when it has none), never for "und" */
  VidTrack forced[] = { { .lang = "eng" },
                        { .lang = "spa", .forced = 1 },
                        { .lang = "und", .name = "English", .forced = 1 },
                        { .lang = "pt-PT", .forced = 1 } };
  assert(find_forced_sub(forced, 4, "en", 0) == forced + 2);
  assert(find_forced_sub(forced, 4, "Spanish", 0) == forced + 1);
  assert(find_forced_sub(forced, 4, "pob", 0) == forced + 3);
  assert(!find_forced_sub(forced, 1, "eng", 0));
  /* Spain's Spanish and Latin America's */
  assert(spanish_of_locale("es-ES") == SPANISH_SPAIN && spanish_of_locale("en_ES.UTF-8") == SPANISH_SPAIN);
  assert(spanish_of_locale("es_MX.UTF-8") == SPANISH_AMERICA && spanish_of_locale("es-419") == SPANISH_AMERICA);
  assert(spanish_of_locale("es-US") == SPANISH_AMERICA && !spanish_of_locale("en-US") && !spanish_of_locale("es"));
  assert(!spanish_of_locale(NULL) && !spanish_of_locale("") && !spanish_of_locale("es-") && !spanish_of_locale("ar"));
  static const struct {
    const char *name;
    int is;
  } said[] = { { "Castellano AC3 5.1", SPANISH_SPAIN },
               { "Spanish (EU)", SPANISH_SPAIN },
               { "Español (España)", SPANISH_SPAIN },
               { "European Spanish", SPANISH_SPAIN },
               { "Español Latino", SPANISH_AMERICA },
               { "Español (Latinoamérica)", SPANISH_AMERICA },
               { "Spanish (LA)", SPANISH_AMERICA },
               { "Spanish (Latin America)", SPANISH_AMERICA },
               { "es-419", SPANISH_AMERICA },
               { "Dual Castellano Latino", SPANISH_ANY },
               { "Español", SPANISH_ANY },
               { "Platinum", SPANISH_ANY },
               { "Español (Argentina)", SPANISH_AMERICA },
               { "Español (Hispanoamérica)", SPANISH_AMERICA },
               { "Film 2024 Latino \xf0\x9f\x87\xaa\xf0\x9f\x87\xb8", SPANISH_AMERICA },
               { "Film 2024 Dual \xf0\x9f\x87\xb2\xf0\x9f\x87\xbd / \xf0\x9f\x87\xaa\xf0\x9f\x87\xb8", SPANISH_ANY },
               { "Film 2024 Castellano \xf0\x9f\x87\xb2\xf0\x9f\x87\xbd \xf0\x9f\x87\xaa\xf0\x9f\x87\xb8",
                 SPANISH_ANY },
               { "Film 2024 \xf0\x9f\x87\xb2\xf0\x9f\x87\xbd", SPANISH_AMERICA },
               { "", SPANISH_ANY } };
  for (size_t i = 0; i < sizeof said / sizeof *said; i++)
    if (spanish_of_name(said[i].name) != said[i].is) {
      printf("FAILED: %s: %d\n", said[i].name, spanish_of_name(said[i].name));
      return 1;
    }
  const VidTrack two[] = { { .idx = 0, .lang = "spa", .name = "Forzados Castellano", .forced = 1 },
                           { .idx = 1, .lang = "spa", .name = "Latino" },
                           { .idx = 2, .lang = "es-ES", .name = "" },
                           { .idx = 3, .lang = "eng", .name = "" } };
  assert(find_embedded_sub(two, 4, "spa", SPANISH_SPAIN) == two + 2);
  assert(find_embedded_sub(two, 4, "spa", SPANISH_AMERICA) == two + 1 &&
         find_embedded_sub(two, 4, "spa", 0) == two + 1);
  const VidTrack both[] = { { .idx = 0, .lang = "spa", .name = "Forzados Latino", .forced = 1 },
                            { .idx = 1, .lang = "spa", .name = "Forzados Castellano", .forced = 1 } };
  assert(find_forced_sub(both, 2, "spa", SPANISH_SPAIN) == both + 1);
  assert(find_forced_sub(both, 2, "spa", 0) == both && find_forced_sub(both, 1, "spa", SPANISH_SPAIN) == both);
  assert(find_embedded_sub(two, 2, "spa", SPANISH_SPAIN) == two + 1); /* the other whole one before a forced one */
  assert(!find_forced_sub(forced, 4, "und", 0) && !find_forced_sub(forced, 4, "", 0) &&
         !find_forced_sub(forced, 4, NULL, 0));
  assert(!find_forced_sub(forced, 4, "fre", 0));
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
  assert(!strcmp(subs_sub_name("spl"), "Spanish (LA)") && !strcmp(subs_sub_name("spn"), "Spanish (EU)"));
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

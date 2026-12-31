#include "core/subs.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>
#include <string.h>

typedef struct {
  const char *code, *name;
} Language;
typedef struct {
  const char *code;
  unsigned short index;
} LanguageCode;
typedef struct {
  const char *code, *iso2;
} LanguageIso2;
#include "core/language_catalog_data.h"

int subs_lang_count(void) {
  return sizeof LANG_CATALOG / sizeof *LANG_CATALOG;
}
const char *subs_lang_option(int i, const char **name) {
  *name = LANG_CATALOG[i].name;
  return LANG_CATALOG[i].code;
}
static int compare_code(const void *key, const void *entry) {
  return strcmp(key, ((const LanguageCode *)entry)->code);
}
static const Language *standard_language(const char *code) {
  const LanguageCode *entry = bsearch(code, LANG_CODES, sizeof LANG_CODES / sizeof *LANG_CODES,
                                      sizeof *LANG_CODES, compare_code);
  return entry ? &LANG_CATALOG[entry->index] : NULL;
}
/* a track's language as a name (the player's chips and lists) */
static const char *LANGS[][2] = {
  { "en", "English" },     { "eng", "English" },    { "fr", "French" },      { "fre", "French" },
  { "fra", "French" },     { "es", "Spanish" },     { "spa", "Spanish" },    { "de", "German" },
  { "ger", "German" },     { "deu", "German" },     { "it", "Italian" },     { "ita", "Italian" },
  { "pt", "Portuguese" },  { "por", "Portuguese" }, { "pob", "Portuguese (BR)" }, { "ru", "Russian" },     { "rus", "Russian" },
  { "ar", "Arabic" },      { "ara", "Arabic" },     { "tr", "Turkish" },     { "tur", "Turkish" },
  { "pl", "Polish" },      { "pol", "Polish" },     { "nl", "Dutch" },       { "dut", "Dutch" },
  { "nld", "Dutch" },      { "sv", "Swedish" },     { "swe", "Swedish" },    { "ja", "Japanese" },
  { "jpn", "Japanese" },   { "ko", "Korean" },      { "kor", "Korean" },     { "zh", "Chinese" },
  { "chi", "Chinese" },    { "zho", "Chinese" },    { "hi", "Hindi" },       { "hin", "Hindi" },
  { "he", "Hebrew" },      { "heb", "Hebrew" },     { "el", "Greek" },       { "gre", "Greek" },
  { "ell", "Greek" },      { "ro", "Romanian" },    { "rum", "Romanian" },   { "ron", "Romanian" },
  { "hu", "Hungarian" },   { "hun", "Hungarian" },  { "cs", "Czech" },       { "cze", "Czech" },
  { "ces", "Czech" },      { "da", "Danish" },      { "dan", "Danish" },     { "fi", "Finnish" },
  { "fin", "Finnish" },    { "no", "Norwegian" },   { "nor", "Norwegian" },  { "nb", "Norwegian" },
  { "nob", "Norwegian" },  { "uk", "Ukrainian" },   { "ukr", "Ukrainian" },  { "th", "Thai" },
  { "tha", "Thai" },       { "vi", "Vietnamese" },  { "vie", "Vietnamese" }, { "id", "Indonesian" },
  { "ind", "Indonesian" }, { "fa", "Persian" },     { "per", "Persian" },    { "fas", "Persian" },
  { "ta", "Tamil" },       { "tam", "Tamil" },      { "te", "Telugu" },      { "tel", "Telugu" },
  { "ml", "Malayalam" },   { "mal", "Malayalam" },  { "kn", "Kannada" },     { "kan", "Kannada" },
  { "bn", "Bengali" },     { "ben", "Bengali" },    { "mr", "Marathi" },     { "mar", "Marathi" },
  { "pa", "Punjabi" },     { "pan", "Punjabi" },
  { NULL, NULL }
};
/* OpenSubtitles' own codes, ahead of the list above */
static const char *SUBNAMES[][2] = { { "spl", "Spanish (LA)" },
                                     { "spn", "Spanish (EU)" },
                                     { "pob", "Portuguese (BR)" },
                                     { "hrv", "Croatian" },
                                     { "bul", "Bulgarian" },
                                     { "bos", "Bosnian" },
                                     { "srp", "Serbian" },
                                     { "slo", "Slovak" },
                                     { "slk", "Slovak" },
                                     { "slv", "Slovenian" },
                                     { "est", "Estonian" },
                                     { "lav", "Latvian" },
                                     { "lit", "Lithuanian" },
                                     { "alb", "Albanian" },
                                     { "sqi", "Albanian" },
                                     { "mac", "Macedonian" },
                                     { "mkd", "Macedonian" },
                                     { "ice", "Icelandic" },
                                     { "isl", "Icelandic" },
                                     { "may", "Malay" },
                                     { "msa", "Malay" },
                                     { "cat", "Catalan" },
                                     { "baq", "Basque" },
                                     { "eus", "Basque" },
                                     { "glg", "Galician" },
                                     { "geo", "Georgian" },
                                     { "kat", "Georgian" },
                                     { "arm", "Armenian" },
                                     { "hye", "Armenian" },
                                     { "ben", "Bengali" },
                                     { "tam", "Tamil" },
                                     { "tel", "Telugu" },
                                     { "urd", "Urdu" },
                                     { "mal", "Malayalam" },
                                     { "sin", "Sinhala" },
                                     { "tgl", "Tagalog" },
                                     { "kur", "Kurdish" },
                                     { "mon", "Mongolian" },
                                     { "ze", "Chinese (bilingual)" },
                                     { "zht", "Chinese (traditional)" },
                                     { "zhe", "Chinese (bilingual)" },
                                     { "zhc", "Chinese (Cantonese)" },
                                     { "ell", "Greek" },
                                     { "ron", "Romanian" },
                                     { "ces", "Czech" },
                                     { "nld", "Dutch" },
                                     { NULL, NULL } };
static const char *lookup(const char *t[][2], const char *k) {
  for (int i = 0; t[i][0]; i++)
    if (!strcmp(t[i][0], k))
      return t[i][1];
  return NULL;
}
static const char *REGIONS[][2] = {
  { "ptbr", "pob" }, { "Portuguese (Brazil)", "pob" },
  { "Portuguese (BR)", "pob" }, { "Português (Brasil)", "pob" }, { "Brazilian", "pob" },
  { "Brazilian Portuguese", "pob" }, { "Português", "por" }, { NULL, NULL }
};
/* the languages as the people who make the files write them: a track named "Castellano", "Inglés" or "Französisch". In
   small letters and without accents */
static const char *const OWN[][2] = {
  { "espanol", "spa" },    { "castellano", "spa" },  { "latino", "spa" },     { "espagnol", "spa" },
  { "spanisch", "spa" },   { "spagnolo", "spa" },    { "espanhol", "spa" },   { "ingles", "eng" },
  { "anglais", "eng" },    { "englisch", "eng" },    { "inglese", "eng" },    { "engels", "eng" },
  { "angielski", "eng" },  { "ingilizce", "eng" },   { "francais", "fre" },   { "frances", "fre" },
  { "francese", "fre" },   { "franzosisch", "fre" }, { "deutsch", "ger" },    { "aleman", "ger" },
  { "allemand", "ger" },   { "tedesco", "ger" },     { "alemao", "ger" },     { "italiano", "ita" },
  { "italien", "ita" },    { "italienisch", "ita" }, { "portugues", "por" },  { "portugais", "por" },
  { "portoghese", "por" }, { "japones", "jpn" },     { "japonais", "jpn" },   { "japanisch", "jpn" },
  { "giapponese", "jpn" }, { "coreano", "kor" },     { "nederlands", "dut" }, { "polski", "pol" },
  { "turkce", "tur" },     { "svenska", "swe" },     { "catala", "cat" },     { "catalan", "cat" },
  { "valenciano", "cat" }, { "gallego", "glg" },     { "galego", "glg" },     { "euskera", "baq" },
  { "euskara", "baq" },    { "русский", "rus" },     { "Русский", "rus" },    { "английский", "eng" },
  { "Английский", "eng" }, { "українська", "ukr" },  { "Українська", "ukr" }
};
static const char *own_name(const char *s, size_t n) {
  static const char AS[] = "aaaaaaaceeeeiiiidnooooo ouuuuy  "; /* U+00C0 to U+00DF, and U+00E0 to U+00FF */
  char w[32];
  size_t o = 0;
  for (size_t i = 0; i < n; i++) {
    unsigned char c = (unsigned char)s[i], d = i + 1 < n ? (unsigned char)s[i + 1] : 0;
    if (o + 1 >= sizeof w)
      return NULL;
    if (c == 0xc3 && d >= 0x80 && d < 0xc0 && AS[d & 31] != ' ') {
      w[o++] = AS[d & 31];
      i++;
    } else
      w[o++] = (char)(c < 0x80 ? tolower(c) : c);
  }
  w[o] = 0;
  for (size_t i = 0; i < sizeof OWN / sizeof *OWN; i++)
    if (!strcmp(w, OWN[i][0]))
      return OWN[i][1];
  return NULL;
}
static const char *canonical(const char *code, char key[4]) {
  if (!code || !*code)
    return "";
  size_t len = strcspn(code, "-_");
  if (len == 2 || len == 3) {
    static const char *const old[][2] = { { "scc", "srp" }, { "scr", "hrv" }, { "hbs", "sh" } };
    /* (codes older files still carry; the three letters of Serbo-Croatian) */
    /* Only strip a subtag from a language tag. Add-ons also send free-form action labels. */
    if (code[len] && (strspn(code, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_") != strlen(code) ||
                      !code[len+1] || strcspn(code+len+1, "-_") > 8))
      return code;
    for (size_t i = 0; i < len; i++)
      key[i] = (char)tolower((unsigned char)code[i]);
    key[len] = 0;
    for (size_t i = 0; i < sizeof old / sizeof *old; i++)
      if (!strcmp(key, old[i][0]))
        return old[i][1];
    if ((!strcmp(key, "pt") || !strcmp(key, "por")) && code[len] && !strncasecmp(code + len + 1, "BR", 2) &&
        (!code[len + 3] || code[len + 3] == '-' || code[len + 3] == '_'))
      return "pob";
    const Language *language = standard_language(key);
    if (language)
      return language->code;
    return lookup(LANGS,key) || lookup(SUBNAMES,key) ? key : code;
  }
  for (int i=0; REGIONS[i][0]; i++)
    if (!strcasecmp(code, REGIONS[i][0]))
      return REGIONS[i][1];
  for (int i=0; LANGS[i][0]; i++)
    if (!strcasecmp(code, LANGS[i][1])) {
      const Language *language = standard_language(LANGS[i][0]);
      return language ? language->code : LANGS[i][0];
    }
  const char *own = own_name(code, strlen(code));
  return own ? own : code;
}
const char *subs_lang_canon(const char *code, char *out, size_t cap) {
  char key[4];
  snprintf(out,cap,"%s",canonical(code,key));
  return out;
}
const char *subs_lang_iso2(const char *code) {
  char key[4];
  const char *canon = canonical(code, key);
  for (size_t i = 0; i < sizeof LANG_ISO2 / sizeof *LANG_ISO2; i++)
    if (!strcmp(LANG_ISO2[i].code, canon))
      return LANG_ISO2[i].iso2;
  return NULL;
}
int subs_lang_match(const char *a, const char *b) {
  if (!a || !b || !*a || !*b)
    return 0;
  if (!strcasecmp(a,b))
    return 1;
  char x[4], y[4];
  return !strcmp(canonical(a,x),canonical(b,y));
}
/* the name of a sound's format at the start of s, as a whole word ("AC3", "DTS-HD", "E-AC-3", "Stereo"), or its
   channels
   ("5.1") */
static int sound_format(const char *s) {
  static const char *const F[] = { "ac3", "ac-3",  "eac3",   "e-ac3",  "e-ac-3",   "dd",   "ddp",
                                   "dd+", "dts",   "aac",    "truehd", "flac",     "opus", "mp3",
                                   "pcm", "dolby", "stereo", "mono",   "surround", "atmos" };
  if (s[0] >= '1' && s[0] <= '9' && s[1] == '.' && s[2] >= '0' && s[2] <= '9')
    return 1;
  for (size_t i = 0; i < sizeof F / sizeof *F; i++) {
    size_t n = strlen(F[i]);
    if (!strncasecmp(s, F[i], n) && strchr(" ([])-,./|_:", s[n]))
      return 1;
  }
  return 0;
}
/* the language of a track: its own code, or, when it has none, the one its name says ("English", "ENG", "Japanese
   5.1", "Castellano"), by the whole name or its first word, then by a language's name anywhere in it ("AC3 5.1
   Castellano"; an English one, "AC3 5.1 English", only after a format); "" when none tells. A short word counts only as
   a common code: DTS and Dub are languages too. The answer is a constant: it stays when another track is asked about */
const char *subs_track_lang(const char *lang, const char *name) {
  if (lang && *lang && (strncasecmp(lang, "und", 3) || (lang[3] && lang[3] != '-' && lang[3] != '_')))
    return lang;
  char word[24], key[4];
  for (int whole = 1; whole >= 0 && name && *name; whole--) {
    snprintf(word, sizeof word, "%.*s", whole ? (int)sizeof word - 1 : (int)strcspn(name, " ([-,/"), name);
    if (!whole && strlen(word) < 3)
      break;
    if ((word[0] && word[1] && (word[2] == '-' || word[2] == '_')) && strlen(word) != 5 && strncasecmp(word, "zh", 2))
      continue; /* (two letters are a code with a country, "pt-BR", not in "HE-AAC" or "Hi-Res") */
    const char *c = canonical(word, key);
    const Language *known = strlen(c) == 3 ? standard_language(c) : NULL;
    if (known && (strlen(word) > 3 || lookup(LANGS, c)))
      return known->code;
    if (!strcasecmp(word, "esp"))
      return "spa";
    if (!strcasecmp(word, "cast")) { /* ("Cast 5.1", "Cast AC3"; not "Cast & Crew Commentary") */
      const char *next = name + 4 + strspn(name + 4, " ([-,/");
      if (!*next || (*next >= '0' && *next <= '9') || sound_format(next))
        return "spa";
    }
    if (!strcasecmp(word, "ing"))
      return "eng";
  }
  int format = name && sound_format(name);
  for (const char *p = name ? name : ""; *p;) {
    size_t n = strcspn(p, " ([])-,./|_+:");
    const char *own = own_name(p, n);
    if (own)
      return own;
    for (int i = 0; format && LANGS[i][0]; i++)
      if (strlen(LANGS[i][0]) == 3 && strlen(LANGS[i][1]) == n && !strncasecmp(p, LANGS[i][1], n)) {
        const Language *known = standard_language(LANGS[i][0]);
        return known ? known->code : LANGS[i][0];
      }
    p += n + (p[n] != 0);
  }
  return "";
}
/* the same for a choice the app makes itself: somebody talking over the film ("English Commentary", "Audio Description
   - English") is no English film, so a language that only such a name says does not count */
const char *subs_track_said(const char *lang, const char *name) {
  static const char *const ASIDE[] = { "comment", "coment", "kommentar", "descri", "deskri", "beschreib", "омментар" };
  const char *said = subs_track_lang(lang, name);
  if (said == lang || !*said)
    return said;
  for (const char *p = name; *p; p++)
    for (size_t i = 0; i < sizeof ASIDE / sizeof *ASIDE; i++)
      if (!strncasecmp(p, ASIDE[i], strlen(ASIDE[i])))
        return "";
  return said;
}
/* no language at all, or a code that says so: undetermined, uncoded, or nothing spoken */
int subs_lang_none(const char *c) {
  if (!c || !*c)
    return 1;
  return strcspn(c, "-_") == 3 && (!strncasecmp(c, "und", 3) || !strncasecmp(c, "mis", 3) || !strncasecmp(c, "zxx", 3));
}
/* The second selection pass only. Grouping and per-language caps always use the exact key. */
const char *subs_lang_fallback(const char *wanted) {
  /* the same language to a viewer, under the two codes files and add-ons use for it */
  static const char *const near[][2] = { { "pob", "por" }, { "por", "pob" }, { "nor", "nob" }, { "nob", "nor" },
                                         { "nno", "nor" }, { "tgl", "fil" }, { "fil", "tgl" }, { "chi", "cmn" },
                                         { "cmn", "chi" }, { "may", "zsm" }, { "zsm", "may" }, { "per", "pes" },
                                         { "pes", "per" }, { "hrv", "sh" },  { "srp", "sh" },  { "bos", "sh" } };
  for (size_t i = 0; i < sizeof near / sizeof *near; i++)
    if (!strcmp(wanted, near[i][0]))
      return near[i][1];
  return NULL;
}
/* after `last` (wanted itself first): the next code its subtitles may have; NULL when no other. Chinese has several:
   add-ons say apart the traditional script and the files with two languages */
const char *subs_lang_after(const char *wanted, const char *last) {
  static const char *const chinese[] = { "chi", "cmn", "zht", "zhe", "ze", "zhc", NULL };
  if (strcmp(wanted, "chi"))
    return last == wanted ? subs_lang_fallback(wanted) : NULL;
  for (int i = 0; chinese[i]; i++)
    if (!strcmp(last, chinese[i]))
      return chinese[i + 1];
  return NULL;
}
/* a viewer who chose `mine` reads this one: the same language under another code, not the other Portuguese */
int subs_lang_reads(const char *mine, const char *lang) {
  char key[24];
  if (!mine || !*mine || !lang || !*lang)
    return 0;
  subs_lang_canon(mine, key, sizeof key);
  int one = !strcmp(key, "por") || !strcmp(key, "pob");
  for (const char *l = key; l; l = one ? NULL : subs_lang_after(key, l))
    if (subs_lang_match(l, lang))
      return 1;
  return 0;
}
const char *subs_lang_name(const char *code) {
  char key[4];
  const char *lang = canonical(code, key);
  const char *name = lookup(LANGS, lang);
  if (name)
    return name;
  if (strcmp(lang, "spl") && strcmp(lang, "spn") && (name = lookup(SUBNAMES, lang)))
    return name;
  const Language *language = standard_language(lang);
  return language ? language->name : NULL;
}
const char *subs_sub_name(const char *code) {
  const char *name = code ? lookup(SUBNAMES,code) : NULL;
  if (name)
    return name;
  char key[4];
  const char *lang = canonical(code,key);
  name = lookup(SUBNAMES,lang);
  return name ? name : subs_lang_name(lang);
}

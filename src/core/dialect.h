#ifndef SB_DIALECT_H
#define SB_DIALECT_H
#include <ctype.h>
#include <string.h>
#include <strings.h>

/* Spain's Spanish and Latin America's are one language in the codes that files and add-ons carry ("spa"), and two dubs
   to those who watch. The names tell them apart: "Castellano", "Latino". */
enum { SPANISH_ANY = 0, SPANISH_SPAIN, SPANISH_AMERICA };
/* the one of a locale ("es-ES", "es_MX.UTF-8", "es-419", and "en-ES" too: it is where the device is). ANY when it tells
   no country of theirs */
static inline int spanish_of_locale(const char *loc) {
  static const char *const america[] = { "419", "MX", "AR", "CO", "CL", "PE", "VE", "EC", "GT", "CU",
                                         "BO",  "DO", "HN", "PY", "SV", "NI", "CR", "PA", "UY", "PR" };
  for (const char *p = loc ? loc : ""; *p && *p != '.' && *p != '@';) {
    size_t n = strcspn(p, "-_.@");
    if (p != loc && n == 2 && !strncasecmp(p, "ES", 2))
      return SPANISH_SPAIN;
    for (size_t i = 0; p != loc && i < sizeof america / sizeof *america; i++)
      if (strlen(america[i]) == n && !strncasecmp(p, america[i], n))
        return SPANISH_AMERICA;
    if (p != loc && n == 2 && !strncasecmp(p, "US", 2) && !strncasecmp(loc, "es", 2))
      return SPANISH_AMERICA;
    p += n;
    if (*p == '-' || *p == '_')
      p++;
  }
  return SPANISH_ANY;
}
/* the one a name or a language's code says ("Castellano 5.1", "Español (Latinoamérica)", "es-419", OpenSubtitles'
   "spl", a flag); ANY when it says neither, or both */
static inline int spanish_of_name(const char *s) {
  static const struct {
    const char *w;
    int whole, is; /* whole: only as a word of its own */
  } W[] = { { "castellano", 0, SPANISH_SPAIN },
            { "castilian", 0, SPANISH_SPAIN },
            { "castilla", 0, SPANISH_SPAIN },
            { "espa\xc3\xb1"
              "a",
              1, SPANISH_SPAIN },
            { "ESPA\xc3\x91"
              "A",
              1, SPANISH_SPAIN },
            { "espana", 1, SPANISH_SPAIN },
            { "spain", 1, SPANISH_SPAIN },
            { "europ", 0, SPANISH_SPAIN },
            { "es-es", 1, SPANISH_SPAIN },
            { "es_es", 1, SPANISH_SPAIN },
            { "spn", 1, SPANISH_SPAIN },
            { "cast", 1, SPANISH_SPAIN },
            { "latin", 0, SPANISH_AMERICA },
            { "latam", 1, SPANISH_AMERICA },
            { "hispanoam", 0, SPANISH_AMERICA },
            { "(argentin", 0, SPANISH_AMERICA },
            { "(m\xc3\xa9x", 0, SPANISH_AMERICA },
            { "lat", 1, SPANISH_AMERICA },
            { "419", 1, SPANISH_AMERICA },
            { "mexic", 0, SPANISH_AMERICA },
            { "m\xc3\xa9xic", 0, SPANISH_AMERICA },
            { "es-mx", 1, SPANISH_AMERICA },
            { "es_mx", 1, SPANISH_AMERICA },
            { "es-la", 1, SPANISH_AMERICA },
            { "spl", 1, SPANISH_AMERICA },
            { "(la)", 0, SPANISH_AMERICA }, /* the app's own names for OpenSubtitles' two */
            { "(eu)", 0, SPANISH_SPAIN } };
  static const char spain[] = "\xf0\x9f\x87\xaa\xf0\x9f\x87\xb8", mexico[] = "\xf0\x9f\x87\xb2\xf0\x9f\x87\xbd";
  int spa = 0, ame = 0, fs = strstr(s, spain) != NULL,
      fa = strstr(s, mexico) || strstr(s, "\xf0\x9f\x92\x83"); /* (the dancer) */
  for (const char *p = s; *p; p++) {
    if (p > s && (isalnum((unsigned char)p[-1]) || (unsigned char)p[-1] >= 0x80))
      continue;
    for (size_t i = 0; i < sizeof W / sizeof *W; i++) {
      size_t n = strlen(W[i].w);
      if (strncasecmp(p, W[i].w, n) || (W[i].whole && (isalnum((unsigned char)p[n]) || (unsigned char)p[n] >= 0x80)))
        continue;
      if (W[i].is == SPANISH_SPAIN)
        spa = 1;
      else
        ame = 1;
    }
  }
  if (spa == ame || (fs && fa)) { /* (a word goes before the one flag beside it: Spain's stands for the language) */
    spa |= fs;
    ame |= fa;
  }
  return spa == ame ? SPANISH_ANY : spa ? SPANISH_SPAIN : SPANISH_AMERICA;
}
/* 1 for the other one than the viewer's: chosen only when there is no better */
static inline int spanish_other(int mine, const char *name) {
  int is = mine ? spanish_of_name(name) : SPANISH_ANY;
  return is && is != mine;
}
#endif

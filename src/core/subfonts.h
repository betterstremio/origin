#pragma once
#include <string.h>
/* The subtitle fonts the app carries: "subsFont" holds an id, or "system" for a font of the device's (ui/subfont.h).
   Cairo and Amiri are for Arabic, Persian and Urdu; with the first two those letters are Noto Sans Arabic's. */
typedef struct {
  const char *id, *name;
  const char *file; /* in assets/fonts, mapped when it is first chosen; NULL: ui/text.c always holds it */
  float leading; /* from one line to the next, times the size */
} SubFont;
/* the player's, for every font but Amiri, which sets the marks under a letter so low that they would read as marks over
   the line below (a kasra there is a fatha): Amiri has its own spacing */
#define SUBFONTS_LEADING 1.35f
static const SubFont SUBFONTS[] = { { "onest", "Onest", NULL, SUBFONTS_LEADING },
                                    { "atkinson", "Atkinson Hyperlegible Next", NULL, SUBFONTS_LEADING },
                                    { "cairo", "Cairo", "Cairo-Bold.ttf", SUBFONTS_LEADING },
                                    { "amiri", "Amiri", "Amiri-Bold.ttf", 1.76f } };
#define SUBFONTS_N ((int)(sizeof SUBFONTS / sizeof *SUBFONTS))
static inline const SubFont *subfonts_find(const char *id) { /* NULL: "system", or an id of a later version */
  for (int i = 0; i < SUBFONTS_N; i++)
    if (!strcmp(SUBFONTS[i].id, id))
      return &SUBFONTS[i];
  return NULL;
}
/* the choice after id in the player: only the fonts that change what is read. arabic: the lines are in the Arabic
   script (Atkinson has none of it), otherwise the Arabic fonts are left out. device: a font of the device's was chosen
   in Settings before, and is still there */
static inline const char *subfonts_next(const char *id, int arabic, int device) {
  const SubFont *f = subfonts_find(id);
  int i = f ? (int)(f - SUBFONTS) + 1 : 0;
  for (; i < SUBFONTS_N; i++)
    if (!i || (SUBFONTS[i].file != NULL) == !!arabic)
      return SUBFONTS[i].id;
  return f && device ? "system" : SUBFONTS[0].id;
}
/* a language written in the Arabic script: its three-letter code, or the two-letter one */
static inline int subfonts_arabic_lang(const char *code) {
  static const char *const L[] = { "ara", "ar",  "per", "fas", "fa",  "urd", "ur",  "kur",
                                   "ku",  "ckb", "pus", "ps",  "snd", "sd",  "uig", "ug" };
  for (size_t i = 0; i < sizeof L / sizeof *L; i++)
    if (!strcmp(L[i], code))
      return 1;
  return 0;
}
static inline int subfonts_arabic_text(const char *s) { /* whether UTF-8 text has a letter of U+0600..U+06FF */
  for (; *s; s++)
    if ((unsigned char)*s >= 0xd8 && (unsigned char)*s <= 0xdb && ((unsigned char)s[1] & 0xc0) == 0x80)
      return 1;
  return 0;
}

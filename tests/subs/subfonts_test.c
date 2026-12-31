#include "core/subfonts.h"
#include <assert.h>
#include <stdio.h>

/* argv[1]: assets/fonts */
int main(int argc, char **argv) {
  assert(argc == 2);
  assert(!strcmp(subfonts_find("amiri")->name, "Amiri"));
  assert(!subfonts_find("system") && !subfonts_find("") && !subfonts_find("later"));
  /* a file named in the list is in the package, with its licence kept beside it */
  for (int i = 0; i < SUBFONTS_N; i++) {
    char p[1200];
    if (!SUBFONTS[i].file)
      continue;
    snprintf(p, sizeof p, "%s/%s", argv[1], SUBFONTS[i].file);
    FILE *f = fopen(p, "rb");
    assert(f);
    unsigned char h[4];
    assert(fread(h, 1, 4, f) == 4 && !memcmp(h, "\0\1\0\0", 4));
    fclose(f);
  }
  /* the player's Font row: Arabic lines */
  assert(!strcmp(subfonts_next("onest", 1, 0), "cairo"));
  assert(!strcmp(subfonts_next("cairo", 1, 0), "amiri"));
  assert(!strcmp(subfonts_next("amiri", 1, 0), "onest"));
  assert(!strcmp(subfonts_next("amiri", 1, 1), "system"));
  assert(!strcmp(subfonts_next("system", 1, 1), "onest"));
  /* other lines */
  assert(!strcmp(subfonts_next("onest", 0, 0), "atkinson"));
  assert(!strcmp(subfonts_next("atkinson", 0, 0), "onest"));
  assert(!strcmp(subfonts_next("atkinson", 0, 1), "system"));
  /* a choice the other kind of lines does not offer leads on, never stays */
  assert(!strcmp(subfonts_next("atkinson", 1, 0), "cairo"));
  assert(!strcmp(subfonts_next("cairo", 0, 0), "onest"));
  assert(!strcmp(subfonts_next("cairo", 0, 1), "system"));
  assert(!strcmp(subfonts_next("later", 0, 0), "onest"));

  assert(subfonts_arabic_lang("ara") && subfonts_arabic_lang("per") && subfonts_arabic_lang("ur"));
  assert(!subfonts_arabic_lang("heb") && !subfonts_arabic_lang("") && !subfonts_arabic_lang("arg"));
  assert(subfonts_arabic_text("- \"Hi\" \xd9\x85\xd8\xb1")); /* مر */
  assert(!subfonts_arabic_text("") && !subfonts_arabic_text("na\xc3\xafve"));
  assert(!subfonts_arabic_text("\xd7\xa9\xd7\x9c\xd7\x95\xd7\x9d")); /* Hebrew */
  assert(!subfonts_arabic_text("\xd8")); /* cut in the middle */

  puts("subfonts ok");
  return 0;
}

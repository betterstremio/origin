/* subfont.c : see subfont.h */
#include "ui/subfont.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/store.h"
#include "core/subfonts.h"
#include "platform/plat.h"
#include "ui/sysfont.h"
#include "ui/text.h"

/* the settings' system font, found again: the stored file when it still holds the family, else the same family where
   the device has it now. Kept until a setting changes, so a file that is gone is looked for once, not every frame. */
static struct {
  int valid, ok, weight;
  float leading;
  char file[1200]; /* the bundled Arabic font chosen, "" for another choice */
  unsigned ser;
  char *font, *name, *path; /* the settings it was found from */
  SysFont f;
} C;
static int same(const char *kept, const char *v) {
  return kept && !strcmp(kept, v);
}
static void keep(char **slot, const char *v) {
  free(*slot);
  *slot = strdup(v);
}
static void refresh(void) {
  if (C.valid && C.ser == store_serial())
    return;
  C.ser = store_serial();
  const char *font = store_get("subsFont", "onest"), *name = store_get("subsFontName", ""),
             *path = store_get("subsFontPath", "");
  if (C.valid && same(C.font, font) && same(C.name, name) && same(C.path, path))
    return; /* (another setting changed, or the playing position was saved: the font file is not read again) */
  C.valid = 1;
  keep(&C.font, font);
  keep(&C.name, name);
  keep(&C.path, path);
  C.ok = sysfont_resolve(name, path, &C.f);
  C.weight = 600;
  C.leading = SUBFONTS_LEADING;
  C.file[0] = 0;
  const SubFont *own = subfonts_find(font);
  if (own && own->file) {
    snprintf(C.file, sizeof C.file, "%s/fonts/%s", plat_asset_dir(), own->file);
    int w = text_user_font(C.file, 0);
    if (w) {
      C.weight = w;
      C.leading = own->leading;
    } else
      C.file[0] = 0;
  } else if (!strcmp(font, "atkinson"))
    C.weight = TEXT_ATKINSON_SEMIBOLD;
  else if (!strcmp(font, "system") && C.ok) {
    int w = text_user_font(C.f.path, C.f.index);
    if (w)
      C.weight = w;
    else
      C.ok = 0; /* (not a font FreeType can open: the app's own is used, and named) */
  }
}
int subfont_system_ok(char *family, int cap) {
  refresh();
  if (C.ok && family)
    snprintf(family, (size_t)cap, "%s", C.f.family);
  return C.ok;
}
int subfont_weight(void) {
  refresh();
  return C.weight;
}
float subfont_leading(void) {
  refresh();
  return C.leading;
}
const char *subfont_arabic_file(void) {
  refresh();
  return C.file;
}

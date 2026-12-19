/* subfont.c : see subfont.h */
#include "ui/subfont.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/store.h"
#include "ui/sysfont.h"
#include "ui/text.h"

/* the settings' system font, found again: the stored file when it still holds the family, else the same family where
   the device has it now. Kept until a setting changes, so a file that is gone is looked for once, not every frame. */
static struct {
  int valid, ok, weight;
  unsigned ser;
  SysFont f;
} C;
static void refresh(void) {
  if (C.valid && C.ser == store_serial())
    return;
  C.valid = 1;
  C.ser = store_serial();
  C.ok = sysfont_resolve(store_get("subsFontName", ""), store_get("subsFontPath", ""), &C.f);
  const char *v = store_get("subsFont", "onest");
  C.weight = 600;
  if (!strcmp(v, "atkinson"))
    C.weight = TEXT_ATKINSON_SEMIBOLD;
  else if (!strcmp(v, "system") && C.ok) {
    int w = text_user_font(C.f.path, C.f.index);
    if (w)
      C.weight = w;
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

#ifndef SB_ASSSCRIPT_H
#define SB_ASSSCRIPT_H
#include "core/subs.h"

/* Whether a SubStation file from outside the film can be drawn styled. libass is given the app's own font (Latin and
   Cyrillic) for whatever the file asks for, so letters it does not have would be empty boxes: such a file stays plain,
   where the device's fonts are used. A few such lines, a song or a sign, do not take the styling from the rest. */
static inline int ass_no_letter(unsigned c) {
  return (c >= 0x370 && c < 0x400) || (c >= 0x530 && c < 0x1d00) || (c >= 0x1f00 && c < 0x2000) ||
         (c >= 0x2c00 && c < 0xe000 && (c < 0xa640 || c >= 0xa7ff)) || (c >= 0xf900 && c < 0xfe00) ||
         (c >= 0xfe30 && c < 0xfff0) || (c >= 0x20000 && c < 0xe0000);
}
static inline int ass_line_fits(const char *t) {
  for (const unsigned char *p = (const unsigned char *)t; *p;) {
    int l = *p < 0x80 ? 1 : (*p & 0xe0) == 0xc0 ? 2 : (*p & 0xf0) == 0xe0 ? 3 : (*p & 0xf8) == 0xf0 ? 4 : 1;
    unsigned c = l == 1 ? *p : *p & (0x7f >> l);
    for (int i = 1; i < l; i++) {
      if ((p[i] & 0xc0) != 0x80)
        return 1; /* (not UTF-8) */
      c = c << 6 | (p[i] & 0x3f);
    }
    if (ass_no_letter(c))
      return 0;
    p += l;
  }
  return 1;
}
static inline int ass_script_fits(const Cue *cues, int n) {
  int no = 0;
  for (int i = 0; i < n; i++)
    no += !ass_line_fits(cues[i].t);
  return no * 4 < n;
}
#endif

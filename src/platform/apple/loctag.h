/* The language tag the app reads (plat_ui_locale) from one of CoreFoundation's preferred languages. CoreFoundation says
   "zh-Hans-CN", "sr-Latn-RS" (a script between the language and the region), "es-419" (a region that is a number) or just
   "en". The readers of the tag (core/i18n.c, core/recs.c) take the first two letters as the language and what follows
   the first '-' as the region: "zh-Hans-CN" gave the region "HA" and "es-419" the region "41", so the picks asked
   for a country that does not exist. The tag is now "language", or "language-REGION" with the region the tag names
   (two letters), else the region the user set in the system (sysRegion, two letters or NULL), else none. Header only,
   so that tests/appleloc can run it without CoreFoundation. */
#ifndef SB_LOCTAG_H
#define SB_LOCTAG_H
#include <stddef.h>

static inline int loctag_alpha(const char *s, int n) {
  for (int i = 0; i < n; i++)
    if (!((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= 'A' && s[i] <= 'Z')))
      return 0;
  return 1;
}
static inline void loctag_normalise(const char *tag, const char *sysRegion, char *out, size_t cap) {
  if (!cap)
    return;
  out[0] = 0;
  if (!tag)
    return;
  size_t n = 0;
  while (tag[n] && tag[n] != '-' && tag[n] != '_')
    n++;
  if (n < 2 || n > 3 || !loctag_alpha(tag, (int)n) || cap < n + 4)
    return;
  for (size_t i = 0; i < n; i++)
    out[i] = (char)(tag[i] | 0x20);
  out[n] = 0;
  const char *region = NULL;
  for (const char *p = tag + n; *p;) {
    p++; /* the separator */
    size_t l = 0;
    while (p[l] && p[l] != '-' && p[l] != '_')
      l++;
    if (l == 1)
      break; /* (an extension, "-u-nu-latn": what follows is not a region) */
    if (l == 2 && loctag_alpha(p, 2)) { /* (a script is 4 letters, a numeric region 3 digits: neither) */
      region = p;
      break;
    }
    p += l;
  }
  if (!region && sysRegion && loctag_alpha(sysRegion, 2) && sysRegion[2] == 0)
    region = sysRegion;
  if (region) {
    out[n] = '-';
    out[n + 1] = (char)(region[0] & ~0x20);
    out[n + 2] = (char)(region[1] & ~0x20);
    out[n + 3] = 0;
  }
}
#endif

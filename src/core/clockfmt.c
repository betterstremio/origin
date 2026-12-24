#include "core/clockfmt.h"
#include "platform/plat.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* regions whose clocks read 12 hours (CLDR's preferred hour format); Canada only in English */
static const char *const H12[] = { "US", "CA", "AU", "NZ", "IN", "PH", "PK", "BD", "MY", "KR", "TW", "HK", "EG",
                                   "SA", "AE", "JO", "KW", "QA", "BH", "OM", "IQ", "SY", "LB", "YE", "LY", "SD" };
int clock_12h_for_locale(const char *loc) {
  if (!loc || !*loc)
    return 0;
  char lang[4] = "", reg[3] = "";
  size_t n = strcspn(loc, "-_.@");
  if (n < sizeof lang)
    snprintf(lang, sizeof lang, "%.*s", (int)n, loc);
  for (const char *p = loc + n; *p == '-' || *p == '_';) { /* the region: the two-letter part after a script */
    const char *s = p + 1;
    size_t k = strcspn(s, "-_.@");
    if (k == 2 && isalpha((unsigned char)s[0]) && isalpha((unsigned char)s[1])) {
      reg[0] = (char)toupper((unsigned char)s[0]);
      reg[1] = (char)toupper((unsigned char)s[1]);
      break;
    }
    p = s + k;
  }
  if (!strcmp(reg, "CA"))
    return strcmp(lang, "fr") != 0;
  for (size_t i = 0; i < sizeof H12 / sizeof H12[0]; i++)
    if (!strcmp(reg, H12[i]))
      return 1;
  return 0;
}
int clock_12h(void) {
  static int v = -1;
  if (v < 0) {
    const char *dev = getenv("SB_CLOCK");
    int sys = dev && *dev ? !strcmp(dev, "24") : plat_clock_24h();
    if (sys < 0) {
      const char *loc = plat_ui_locale();
      if (!loc)
        loc = getenv("LC_ALL") && *getenv("LC_ALL") ? getenv("LC_ALL") : getenv("LANG");
      v = clock_12h_for_locale(loc);
    } else
      v = !sys;
  }
  return v;
}
void clock_hm(char *out, size_t cap, int hour, int min) {
  if (clock_12h())
    snprintf(out, cap, "%d:%02d", hour % 12 ? hour % 12 : 12, min);
  else
    snprintf(out, cap, "%02d:%02d", hour, min);
}
void clock_hour(char *out, size_t cap, int hour) {
  if (clock_12h())
    snprintf(out, cap, "%d", hour % 12 ? hour % 12 : 12);
  else
    snprintf(out, cap, "%02d", hour);
}

/* tests/clockfmt: 12 or 24 hours from the system's setting or the locale's region (src/core/clockfmt.c), no app */
#include "core/clockfmt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, sys24 = -1;
static const char *sysLoc;
int plat_clock_24h(void) {
  return sys24;
}
const char *plat_ui_locale(void) {
  return sysLoc;
}

static void loc(const char *in, int want) {
  int got = clock_12h_for_locale(in);
  fails += got != want;
  printf("%s \"%s\" -> %s\n", got == want ? "ok  " : "FAIL", in ? in : "(null)", got ? "12 h" : "24 h");
}
static void hm(int h, int m, const char *want) {
  char s[16];
  clock_hm(s, sizeof s, h, m);
  int pass = !strcmp(s, want);
  fails += !pass;
  printf("%s %02d:%02d -> \"%s\"\n", pass ? "ok  " : "FAIL", h, m, s);
}

int main(void) {
  loc("en-US", 1);
  loc("en_US.UTF-8", 1);
  loc("en-GB", 0);
  loc("en-IE", 0);
  loc("en-AU", 1);
  loc("en-CA", 1);
  loc("fr-CA", 0);
  loc("fr_CA.UTF-8", 0);
  loc("es-ES", 0);
  loc("es-US", 1);
  loc("de-DE", 0);
  loc("ar-SA", 1);
  loc("ar-MA", 0);
  loc("zh-Hant-TW", 1);
  loc("sr-Latn-RS", 0);
  loc("en-us", 1);
  loc("en", 0);
  loc("C", 0);
  loc("", 0);
  loc(NULL, 0);
  loc("es-419", 0);
  sys24 = 0; /* the system says 12 hours: the locale does not matter */
  sysLoc = "de-DE";
  hm(0, 5, "12:05");
  hm(9, 48, "9:48");
  hm(12, 0, "12:00");
  hm(21, 48, "9:48");
  char h[8];
  clock_hour(h, sizeof h, 21);
  fails += strcmp(h, "9") != 0;
  printf("%s hour 21 -> \"%s\"\n", strcmp(h, "9") ? "FAIL" : "ok  ", h);
  printf("%s\n", fails ? "FAILED" : "all passed");
  return fails != 0;
}

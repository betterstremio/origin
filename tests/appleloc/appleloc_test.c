/* tests/appleloc: the language tag the Apple packages give the app (src/platform/apple/loctag.h), no CoreFoundation */
#include "platform/apple/loctag.h"
#include <stdio.h>
#include <string.h>

static int fails;
static void tag(const char *in, const char *sys, const char *want) {
  char o[32];
  loctag_normalise(in, sys, o, sizeof o);
  int pass = !strcmp(o, want);
  fails += !pass;
  printf("%s %s + %s -> \"%s\"%s%s%s\n", pass ? "ok  " : "FAIL", in ? in : "(null)", sys ? sys : "(none)", o,
         pass ? "" : " (want \"", pass ? "" : want, pass ? "" : "\")");
}

int main(void) {
  tag("en-GB", "US", "en-GB"); /* the tag's own region wins */
  tag("pt-BR", NULL, "pt-BR"); /* (core/i18n.c picks Brazilian Portuguese by it) */
  tag("pt-PT", "BR", "pt-PT");
  tag("zh-Hans-CN", NULL, "zh-CN"); /* a script is not a region: this was "zh-HA" */
  tag("zh-Hant-TW", "US", "zh-TW");
  tag("sr-Latn-RS", NULL, "sr-RS");
  tag("zh-Hans", "SG", "zh-SG"); /* no region in the tag: the one the user set */
  tag("zh-Hans", NULL, "zh");
  tag("es-419", "MX", "es-MX"); /* a numeric region is not one either: this was "es-41" */
  tag("es-419", NULL, "es");
  tag("en", "IE", "en-IE");
  tag("en", NULL, "en");
  tag("en", "", "en");
  tag("en", "ESP", "en"); /* not two letters */
  tag("en_ES", NULL, "en-ES"); /* an underscore, as POSIX writes it */
  tag("EN-gb", NULL, "en-GB");
  tag("fil-PH", NULL, "fil-PH");
  tag("en-US-u-ca-gregory", NULL, "en-US"); /* extensions after the region are left out */
  tag("de-u-nu-latn", "AT", "de-AT"); /* "u" is one letter: not a region */
  tag("", "US", "");
  tag("e", "US", "");
  tag("english", "US", "");
  tag("12-34", "US", "");
  tag(NULL, "US", "");
  char tiny[4];
  loctag_normalise("en-GB", NULL, tiny, sizeof tiny);
  fails += tiny[0] != 0;
  printf("%s a buffer too small gives an empty tag\n", tiny[0] ? "FAIL" : "ok  ");
  printf(fails ? "%d FAILED\n" : "all ok\n", fails);
  return fails != 0;
}

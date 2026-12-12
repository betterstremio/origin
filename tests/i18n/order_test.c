/* The strings of a language are read from assets/i18n/<code>.json and then <code>.*.json, in name order: a string that
   two of them hold takes the value of the last one, on every file system. The files here are made in the opposite
   order, so a listing in creation order (or in a hash order) would not pass. */
#include "core/i18n.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

const char *store_get(const char *k, const char *d) {
  (void)k;
  return d;
}
void store_set(const char *k, const char *v) {
  (void)k;
  (void)v;
}
static const char *platform_locale = "en-US";
const char *plat_ui_locale(void) {
  return platform_locale;
}

static void put(const char *dir, const char *name, const char *json) {
  char p[512];
  snprintf(p, sizeof p, "%s/i18n/%s", dir, name);
  FILE *f = fopen(p, "w");
  assert(f);
  fputs(json, f);
  fclose(f);
}

int main(void) {
  char dir[] = "/tmp/i18n_order_XXXXXX";
  assert(mkdtemp(dir));
  char sub[512];
  snprintf(sub, sizeof sub, "%s/i18n", dir);
  assert(!mkdir(sub, 0700));
  put(dir, "de.zeta.json", "{\"Word\":\"zeta\",\"Zeta only\":\"z\"}");
  put(dir, "de.mid.json", "{\"Word\":\"mid\",\"Mid only\":\"m\"}");
  put(dir, "de.alpha.json", "{\"Word\":\"alpha\",\"Alpha only\":\"a\"}");
  put(dir, "de.json", "{\"Word\":\"base\",\"Base only\":\"b\"}");
  put(dir, "de-extra.json", "{\"Word\":\"not for de\"}"); /* another language's file: not read */
  assert(i18n_init(dir, "de"));
  assert(!strcmp(T("Word"), "zeta"));
  assert(!strcmp(T("Base only"), "b"));
  assert(!strcmp(T("Alpha only"), "a"));
  assert(!strcmp(T("Mid only"), "m"));
  assert(!strcmp(T("Zeta only"), "z"));
  assert(!strcmp(T("Not there"), "Not there"));
  assert(i18n_init(dir, "en"));
  assert(!strcmp(i18n_tv_lang(), "en"));
  platform_locale = "de-DE"; /* the settings service replies after the fallback was cached */
  i18n_refresh_tv_lang();
  assert(!strcmp(i18n_tv_lang(), "de"));
  assert(!strcmp(i18n_lang(), "en")); /* refreshing the device locale leaves a manual preference alone */
  assert(i18n_init(dir, "auto"));
  assert(!strcmp(i18n_lang(), "de"));
  assert(!strcmp(T("Word"), "zeta"));
  char cmd[600];
  snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
  assert(!system(cmd));
  printf("i18n load order: ok\n");
  return 0;
}

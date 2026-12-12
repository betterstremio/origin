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

static struct {
  char k[40], v[40];
} kv[16];
const char *store_get(const char *k, const char *d) {
  for (int i = 0; i < 16; i++)
    if (!strcmp(kv[i].k, k))
      return kv[i].v;
  return d;
}
void store_set(const char *k, const char *v) {
  int i = 0;
  while (i < 15 && kv[i].k[0] && strcmp(kv[i].k, k))
    i++;
  snprintf(kv[i].k, sizeof kv[i].k, "%s", k);
  snprintf(kv[i].v, sizeof kv[i].v, "%s", v);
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
  /* the first start (TV language en) chose the subtitle and audio languages */
  assert(!strcmp(store_get("subsLang", ""), "eng") && !strcmp(store_get("defaultAudioTrack", ""), "eng"));
  assert(!i18n_refresh_tv_lang()); /* the same answer again: nothing changed */
  platform_locale = "en-GB";
  assert(!i18n_refresh_tv_lang()); /* another region of the same language: nothing changed */
  platform_locale = "de-DE"; /* the settings service replies after the fallback was cached */
  assert(i18n_refresh_tv_lang());
  assert(!strcmp(i18n_tv_lang(), "de"));
  assert(!strcmp(i18n_lang(), "en")); /* refreshing the device locale leaves a manual preference alone */
  /* the defaults the first start chose follow the late answer */
  assert(!strcmp(store_get("subsLang", ""), "ger") && !strcmp(store_get("defaultAudioTrack", ""), "ger"));
  store_set("subsLang", "spa"); /* a choice made in Settings is not overridden by a later answer */
  platform_locale = "fr-FR";
  assert(i18n_refresh_tv_lang());
  assert(!strcmp(store_get("subsLang", ""), "spa") && !strcmp(store_get("defaultAudioTrack", ""), "fre"));
  platform_locale = "de-DE";
  assert(i18n_refresh_tv_lang());
  assert(i18n_init(dir, "auto"));
  assert(!strcmp(i18n_lang(), "de"));
  assert(!strcmp(T("Word"), "zeta"));
  char cmd[600];
  snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
  assert(!system(cmd));
  printf("i18n load order: ok\n");
  return 0;
}

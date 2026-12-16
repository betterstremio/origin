/* The strings of a language are read from assets/i18n/<code>.json and then <code>.*.json, in name order: a string that
   two of them hold takes the value of the last one, on every file system. The files here are made in the opposite
   order, so a listing in creation order (or in a hash order) would not pass. */
#include "core/i18n.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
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
  /* Auto started on pt-BR and the TV later says pt-PT: the subtitle default follows the Portuguese the UI will have */
  store_set("subsLang", "ger"); /* (what this run wrote last) */
  platform_locale = "pt-BR";
  assert(i18n_refresh_tv_lang());
  assert(!strcmp(store_get("subsLang", ""), "pob"));
  assert(i18n_init(dir, "auto"));
  assert(!strcmp(i18n_lang(), "pt-BR"));
  platform_locale = "pt-PT";
  assert(i18n_refresh_tv_lang());
  assert(!strcmp(store_get("subsLang", ""), "por") && !strcmp(store_get("defaultAudioTrack", ""), "por"));
  assert(i18n_init(dir, "auto"));
  assert(!strcmp(i18n_lang(), "pt"));

  /* a language with thousands of strings loads in linear time and a string read again keeps one entry */
  {
    char *big = malloc(1 << 20), *o = big;
    o += sprintf(o, "{");
    for (int i = 0; i < 20000; i++)
      o += sprintf(o, "%s\"key %d\":\"value %d\"", i ? "," : "", i, i);
    o += sprintf(o, "}");
    put(dir, "fr.json", big);
    free(big);
    put(dir, "fr.over.json", "{\"key 7\":\"over\",\"key 19999\":\"last\"}");
    clock_t t0 = clock();
    assert(i18n_init(dir, "fr"));
    double ms = (double)(clock() - t0) * 1000 / CLOCKS_PER_SEC;
    assert(!strcmp(T("key 0"), "value 0"));
    assert(!strcmp(T("key 7"), "over"));
    assert(!strcmp(T("key 19999"), "last"));
    assert(!strcmp(T("key 12345"), "value 12345"));
    assert(!strcmp(i18n_key_of("value 8"), "key 8"));
    assert(ms < 1500); /* 20000 strings took minutes in the list-walking merge on a TV; this is a few ms */
  }
  /* a packed language (tools/i18n-check.py --stage-assets) holds all of its files: the ones an older copy left beside
     it are not read, so they cannot override it */
  put(dir, "it.json", "{\"Word\":\"new\",\"Only new\":\"n\",\"__packed\":true}");
  put(dir, "it.zeta.json", "{\"Word\":\"stale\",\"Only stale\":\"s\"}");
  assert(i18n_init(dir, "it"));
  assert(!strcmp(T("Word"), "new"));
  assert(!strcmp(T("Only new"), "n"));
  assert(!strcmp(T("Only stale"), "Only stale"));
  assert(!strcmp(T("__packed"), "__packed")); /* (the marker is no string) */
  /* plural categories (CLDR) and Tn */
  assert(i18n_plural("en", 1) == PLURAL_ONE && i18n_plural("en", 2) == PLURAL_OTHER &&
         i18n_plural("en", 0) == PLURAL_OTHER);
  assert(i18n_plural("fr", 0) == PLURAL_ONE && i18n_plural("fr", 2) == PLURAL_OTHER);
  assert(i18n_plural("ru", 1) == PLURAL_ONE && i18n_plural("ru", 21) == PLURAL_ONE &&
         i18n_plural("ru", 11) == PLURAL_MANY);
  assert(i18n_plural("ru", 2) == PLURAL_FEW && i18n_plural("ru", 24) == PLURAL_FEW &&
         i18n_plural("ru", 12) == PLURAL_MANY);
  assert(i18n_plural("ru", 5) == PLURAL_MANY && i18n_plural("ru", 100) == PLURAL_MANY &&
         i18n_plural("ru", 101) == PLURAL_ONE);
  assert(i18n_plural("pl", 1) == PLURAL_ONE && i18n_plural("pl", 21) == PLURAL_MANY &&
         i18n_plural("pl", 22) == PLURAL_FEW);
  assert(i18n_plural("pl", 12) == PLURAL_MANY && i18n_plural("pl", 5) == PLURAL_MANY);
  assert(i18n_plural("ar", 0) == PLURAL_ZERO && i18n_plural("ar", 1) == PLURAL_ONE &&
         i18n_plural("ar", 2) == PLURAL_TWO);
  assert(i18n_plural("ar", 3) == PLURAL_FEW && i18n_plural("ar", 10) == PLURAL_FEW &&
         i18n_plural("ar", 11) == PLURAL_MANY);
  assert(i18n_plural("ar", 99) == PLURAL_MANY && i18n_plural("ar", 100) == PLURAL_OTHER &&
         i18n_plural("ar", 103) == PLURAL_FEW);
  put(dir, "ru.json",
      "{\"{n} years ago\":\"{n} лет назад\",\"{n} years ago#one\":\"{n} год назад\",\"{n} years ago#few\":\"{n} года назад\"}");
  assert(i18n_init(dir, "ru"));
  assert(!strcmp(Tn("{n} years ago", 21), "21 год назад"));
  assert(!strcmp(Tn("{n} years ago", 3), "3 года назад"));
  assert(!strcmp(Tn("{n} years ago", 7), "7 лет назад"));
  assert(!strcmp(Tn("{n} years ago", 11), "11 лет назад"));
  assert(!strcmp(Tn("{n} years", 3), "3 years")); /* a string with no entry stays English */
  /* a variant left blank falls back to the plain translation, not to its own key */
  put(dir, "ru.json",
      "{\"{n} years ago\":\"{n} лет назад\",\"{n} years ago#few\":\"\"}");
  assert(i18n_init(dir, "ru"));
  assert(!strcmp(Tn("{n} years ago", 3), "3 лет назад"));
  assert(i18n_init(dir, "en"));
  assert(!strcmp(Tn("{n} years ago", 3), "3 years ago"));
  char cmd[600];
  snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
  assert(!system(cmd));
  printf("i18n load order: ok\n");
  return 0;
}

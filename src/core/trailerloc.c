#include "core/trailerloc.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>

static const char *T3[][2] = { { "eng", "en" }, { "spa", "es" }, { "fre", "fr" }, { "fra", "fr" }, { "ger", "de" },
                               { "deu", "de" }, { "ita", "it" }, { "por", "pt" }, { "pob", "pt" }, { "rus", "ru" },
                               { "tur", "tr" }, { "pol", "pl" }, { "dut", "nl" }, { "nld", "nl" }, { "swe", "sv" },
                               { "heb", "he" }, { "hin", "hi" }, { "tam", "ta" }, { "tel", "te" }, { "mal", "ml" },
                               { "kan", "kn" }, { "ben", "bn" }, { "mar", "mr" }, { "pan", "pa" }, { "jpn", "ja" },
                               { "kor", "ko" }, { "chi", "zh" }, { "zho", "zh" }, { "ara", "ar" } };
static int lower(int c) {
  return c >= 'A' && c <= 'Z' ? c + 32 : c;
}
int trailerloc_code(const char *pref, int audioOn, const char *audio, const char *ui, char two[3], char region[3]) {
  two[0] = region[0] = 0;
  const char *s = pref && *pref ? pref : "auto";
  if (!strcasecmp(s, "off"))
    return 0;
  if (!strcasecmp(s, "auto"))
    s = audioOn && audio && *audio ? audio : ui ? ui : "";
  char b[16];
  size_t n = 0;
  for (; s[n] && n < sizeof b - 1; n++)
    b[n] = (char)lower((unsigned char)s[n]);
  b[n] = 0;
  const char *rg = NULL;
  if (n == 3) {
    for (size_t i = 0; i < sizeof T3 / sizeof T3[0] && !two[0]; i++)
      if (!strcmp(b, T3[i][0])) {
        two[0] = T3[i][1][0];
        two[1] = T3[i][1][1];
        two[2] = 0;
      }
    if (!strcmp(b, "pob"))
      rg = "BR";
    else if (!strcmp(b, "por"))
      rg = "PT";
  } else if (n == 2 || (n == 5 && b[2] == '-')) {
    if (b[0] < 'a' || b[0] > 'z' || b[1] < 'a' || b[1] > 'z')
      return 0;
    two[0] = b[0];
    two[1] = b[1];
    two[2] = 0;
    if (n == 5 && !strcmp(two, "pt"))
      rg = !strcmp(b + 3, "br") ? "BR" : "PT";
  }
  if (!two[0] || !strcmp(two, "en")) {
    two[0] = 0;
    return 0;
  }
  if (rg)
    snprintf(region, 3, "%s", rg);
  return 1;
}
static int yt_key_ok(const char *s) {
  size_t n = strlen(s);
  if (n < 6 || n > 16)
    return 0;
  for (size_t i = 0; i < n; i++) {
    char c = s[i];
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-'))
      return 0;
  }
  return 1;
}
static const char *str(const cJSON *o, const char *k) {
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
  return cJSON_IsString(v) && v->valuestring ? v->valuestring : "";
}
int trailerloc_pick(const cJSON *results, const char *two, const char *region, char key[20], char name[64]) {
  const cJSON *v;
  int best = 0;
  key[0] = name[0] = 0;
  if (!cJSON_IsArray(results) || !two || !*two)
    return 0;
  cJSON_ArrayForEach(v, results) {
    if (strcasecmp(str(v, "site"), "YouTube") || strcasecmp(str(v, "iso_639_1"), two) || !yt_key_ok(str(v, "key")))
      continue;
    const char *ty = str(v, "type");
    int sc = !strcmp(ty, "Trailer") ? 100 : !strcmp(ty, "Teaser") ? 40 : 0;
    if (!sc)
      continue; /* clips, featurettes, behind the scenes: not a trailer */
    const cJSON *off = cJSON_GetObjectItemCaseSensitive(v, "official");
    if (cJSON_IsTrue(off))
      sc += 20;
    if (region && *region && !strcasecmp(str(v, "iso_3166_1"), region))
      sc += 10;
    if (sc > best) { /* a tie keeps the first: TMDB lists the newest first */
      best = sc;
      snprintf(key, 20, "%s", str(v, "key"));
      snprintf(name, 64, "%s", str(v, "name"));
    }
  }
  return best > 0;
}

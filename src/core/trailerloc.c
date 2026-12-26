#include "core/trailerloc.h"
#include "core/json.h"
#include "core/subs.h"
#include "core/trailer_youtube.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

/* a region written after the language ("pt-BR", "es-ES"): its two letters, upper case, into region[] */
static void tag_region(const char *s, char region[3]) {
  if (strlen(s) != 5 || (s[2] != '-' && s[2] != '_') || !isalpha((unsigned char)s[3]) || !isalpha((unsigned char)s[4]))
    return;
  region[0] = (char)toupper((unsigned char)s[3]);
  region[1] = (char)toupper((unsigned char)s[4]);
  region[2] = 0;
}
int trailerloc_code(const char *pref, int audioOn, const char *audio, const char *ui, char two[3], char region[3]) {
  two[0] = region[0] = 0;
  const char *s = pref && *pref ? pref : "auto";
  if (!strcasecmp(s, "off"))
    return 0;
  if (!strcasecmp(s, "auto"))
    s = audioOn && audio && *audio ? audio : ui ? ui : "";
  char canon[16];
  subs_lang_canon(s, canon, sizeof canon);
  const char *iso2 = subs_lang_iso2(canon);
  if (!iso2 || !strcmp(iso2, "en"))
    return 0;
  snprintf(two, 3, "%s", iso2);
  if (!strcmp(canon, "pob"))
    snprintf(region, 3, "BR");
  else
    tag_region(s, region);
  if (!region[0] && !strcmp(canon, "por"))
    snprintf(region, 3, "PT"); /* (Portuguese with no region, "por" or the app's "pt": Portugal's, not Brazil's) */
  return 1;
}
int trailerloc_pick(const cJSON *results, const char *two, const char *region, char key[20], char name[64]) {
  const cJSON *v;
  int best = 0;
  key[0] = name[0] = 0;
  if (!cJSON_IsArray(results) || !two || !*two)
    return 0;
  cJSON_ArrayForEach(v, results) {
    const char *id = js_str(v, "key", "");
    if (strcasecmp(js_str(v, "site", ""), "YouTube") || strcasecmp(js_str(v, "iso_639_1", ""), two) || !valid_yt(id))
      continue;
    const char *ty = js_str(v, "type", "");
    int sc = !strcmp(ty, "Trailer") ? 100 : !strcmp(ty, "Teaser") ? 40 : 0;
    if (!sc)
      continue; /* clips, featurettes, behind the scenes: not a trailer */
    const cJSON *off = cJSON_GetObjectItemCaseSensitive(v, "official");
    if (cJSON_IsTrue(off))
      sc += 20;
    if (region && *region && !strcasecmp(js_str(v, "iso_3166_1", ""), region))
      sc += 30; /* (before "official": the other country's official trailer speaks another Portuguese or Spanish) */
    if (sc > best) { /* a tie keeps the first: TMDB lists the newest first */
      best = sc;
      snprintf(key, 20, "%s", id);
      snprintf(name, 64, "%s", js_str(v, "name", ""));
    }
  }
  return best > 0;
}
int trailerloc_own(const cJSON *meta, const char *two, const char *region, char key[20], char name[64]) {
  static const char *const LISTS[] = { "trailers", "trailerStreams" };
  int best = 0;
  key[0] = name[0] = 0;
  if (!two || !*two)
    return 0;
  for (int i = 0; i < 2; i++) {
    const cJSON *v;
    cJSON_ArrayForEach(v, js_arr(meta, LISTS[i])) {
      const char *lang = js_str(v, "lang", ""), *id = js_str(v, "ytId", js_str(v, "source", ""));
      char r[3] = "";
      if (strncasecmp(lang, two, 2) || (lang[2] && lang[2] != '-' && lang[2] != '_') || !valid_yt(id))
        continue;
      const char *ty = js_str(v, "type", "");
      if (*ty && strcasecmp(ty, "Trailer") && strcasecmp(ty, "Teaser"))
        continue; /* (a clip or a featurette, as in TMDB's list) */
      tag_region(lang, r);
      int sc = region && *region && !strcmp(r, region) ? 2 : 1;
      if (sc > best) {
        best = sc;
        snprintf(key, 20, "%s", id);
        snprintf(name, 64, "%s", js_str(v, "name", js_str(v, "title", "")));
      }
    }
  }
  return best > 0;
}
void trailerloc_videos_path(const char *kind, int id, const char *lang, const char *region, char *out, size_t cap) {
  char in[12] = "";
  if (region && *region)
    snprintf(in, sizeof in, "%s-%s,", lang, region);
  snprintf(out, cap, "/%s/%d/videos?language=%s&include_video_language=%s%s", kind ? kind : "movie", id, lang, in,
           lang);
}

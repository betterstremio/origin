#ifndef SB_SUBPICK_H
#define SB_SUBPICK_H
#include "core/video.h"
#include "core/subs.h"
#include <strings.h>

static inline const VidTrack *find_embedded_sub(const VidTrack *tracks, int n, const char *want) {
  const VidTrack *best = NULL;
  for (int i = 0; i < n; i++) {
    const VidTrack *track = &tracks[i];
    const char *lang = track->lang;
    if (!*lang || (!strncasecmp(lang, "und", 3) && (!lang[3] || lang[3] == '-' || lang[3] == '_')))
      lang = track->name;
    if (subs_lang_match(lang, want) && (!best || (best->forced && !track->forced)))
      best = track;
  }
  return best;
}

static inline const VidTrack *file_first_track(const VidTrack *tracks, int n, const char *want) {
  const VidTrack *exact = find_embedded_sub(tracks, n, want);
  const char *fallback = subs_lang_fallback(want);
  return exact || !fallback ? exact : find_embedded_sub(tracks, n, fallback);
}
/* Settings > Subtitles > "Forced subtitles": with no other subtitle chosen, the file's forced track in the language of
   the sound (the lines it translates: signs, a scene in another language), as Stremio does. None for a sound with no
   language */
static inline const VidTrack *find_forced_sub(const VidTrack *tracks, int n, const char *audio) {
  if (!audio || !*audio || !strncasecmp(audio, "und", 3))
    return NULL;
  const char *fallback = subs_lang_fallback(audio);
  for (int i = 0; i < n; i++) {
    const char *lang = tracks[i].lang;
    if (!*lang || (!strncasecmp(lang, "und", 3) && (!lang[3] || lang[3] == '-' || lang[3] == '_')))
      lang = tracks[i].name;
    if (tracks[i].forced && (subs_lang_match(lang, audio) || (fallback && subs_lang_match(lang, fallback))))
      return &tracks[i];
  }
  return NULL;
}
#endif

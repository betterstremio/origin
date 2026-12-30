#ifndef SB_SUBPICK_H
#define SB_SUBPICK_H
#include "core/video.h"
#include "core/subs.h"
#include "core/dialect.h"
#include <strings.h>

/* The MKV index is the ordinal among all subtitle tracks, including bitmap tracks.
   Reject a contradictory language or a non-text codec even when the ordinal matches. */
static inline int native_text_match(const VidTrack *file, const VidTrack *backend) {
  const char *c = backend->codec;
  if (file->idx != backend->idx || (*c && strcasecmp(c, "srt") && strcasecmp(c, "subrip") &&
                                    strcasecmp(c, "webvtt") && strcasecmp(c, "text")))
    return 0;
  return !*file->lang || !*backend->lang || !strcasecmp(file->lang, "und") ||
         !strcasecmp(backend->lang, "und") || subs_lang_match(file->lang, backend->lang);
}

/* which Spanish a track is in: by its name, else by its own code ("es-419") */
static inline int track_other_spanish(int mine, const char *lang, const char *name) {
  return subs_lang_match(lang, "spa") && spanish_other(mine, spanish_of_name(name) ? name : lang);
}
/* a whole track before a forced one, then one in the viewer's own Spanish (mine), then the first */
static inline const VidTrack *find_embedded_sub(const VidTrack *tracks, int n, const char *want, int mine) {
  int bestOff = 0;
  const VidTrack *best = NULL;
  for (int i = 0; i < n; i++) {
    const VidTrack *track = &tracks[i];
    const char *lang = track->lang;
    if (!*lang || (!strncasecmp(lang, "und", 3) && (!lang[3] || lang[3] == '-' || lang[3] == '_')))
      lang = track->name;
    int off = 2 * !!track->forced + track_other_spanish(mine, lang, track->name);
    if (subs_lang_match(lang, want) && (!best || off < bestOff)) {
      best = track;
      bestOff = off;
    }
  }
  return best;
}

static inline const VidTrack *file_first_track(const VidTrack *tracks, int n, const char *want, int mine) {
  const VidTrack *exact = find_embedded_sub(tracks, n, want, mine);
  const char *fallback = subs_lang_fallback(want);
  return exact || !fallback ? exact : find_embedded_sub(tracks, n, fallback, mine);
}
/* Settings > Subtitles > "Forced subtitles": with no other subtitle chosen, the file's forced track in the language of
   the sound (the lines it translates: signs, a scene in another language), as Stremio does. None for a sound with no
   language */
static inline const VidTrack *find_forced_sub(const VidTrack *tracks, int n, const char *audio, int mine) {
  if (!audio || !*audio || !strncasecmp(audio, "und", 3))
    return NULL;
  const char *fallback = subs_lang_fallback(audio);
  const VidTrack *other = NULL; /* in the other Spanish */
  for (int i = 0; i < n; i++) {
    const char *lang = tracks[i].lang;
    if (!*lang || (!strncasecmp(lang, "und", 3) && (!lang[3] || lang[3] == '-' || lang[3] == '_')))
      lang = tracks[i].name;
    if (tracks[i].forced && (subs_lang_match(lang, audio) || (fallback && subs_lang_match(lang, fallback)))) {
      if (!track_other_spanish(mine, lang, tracks[i].name))
        return &tracks[i];
      other = other ? other : &tracks[i];
    }
  }
  return other;
}
#endif

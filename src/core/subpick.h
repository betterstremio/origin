#ifndef SB_SUBPICK_H
#define SB_SUBPICK_H
#include "core/video.h"
#include "core/subs.h"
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
/* a track whose name says that it is not the dialogue */
static inline int sub_named_other(const char *name) {
  static const char *const W[] = { "comment", "coment", "kommentar", "sign", "song", "karaoke", "forced", "lyric" };
  for (; *name; name++)
    for (size_t i = 0; i < sizeof W / sizeof *W; i++)
      if (!strncasecmp(name, W[i], strlen(W[i])))
        return 1;
  return 0;
}
/* A track the app chose may turn out to hold only the signs, with nothing in the file that says so (no "forced" flag,
   no name): two Spanish tracks, one of 14 lines and one of 2,842. lines[i]: how many track i has, -1 not known. The
   place of the fullest track in the same language when the chosen one (cur) has under a quarter of its lines, else -1.
   One with SUB_SIGNS_MOST lines or more is no track of signs: a styled track beside the dialogue can have thousands for
   its karaoke. Nor is a commentary, or one named as signs or songs, a replacement */
#define SUB_FULL_LINES 100
#define SUB_SIGNS_MOST 200
static inline int fuller_sub(const VidTrack *tracks, const int *lines, int n, int cur) {
  int best = -1;
  if (cur < 0 || cur >= n || lines[cur] < 0 || lines[cur] >= SUB_SIGNS_MOST || tracks[cur].forced)
    return -1;
  for (int i = 0; i < n; i++) {
    if (i == cur || tracks[i].forced || lines[i] < SUB_FULL_LINES || lines[cur] >= lines[i] / 4 ||
        sub_named_other(tracks[i].name))
      continue;
    const char *a = tracks[i].lang, *b = tracks[cur].lang;
    if (!*a || !strncasecmp(a, "und", 3))
      a = tracks[i].name;
    if (!*b || !strncasecmp(b, "und", 3))
      b = tracks[cur].name;
    if (subs_lang_match(a, b) && (best < 0 || lines[i] > lines[best]))
      best = i;
  }
  return best;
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

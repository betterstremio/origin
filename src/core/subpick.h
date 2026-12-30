#ifndef SB_SUBPICK_H
#define SB_SUBPICK_H
#include "core/video.h"
#include "core/subs.h"
#include <ctype.h>
#include <string.h>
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

/* Settings > Subtitles > "Subtitles for the hard of hearing": they also tell the sounds and who speaks */
enum { SDH_ANY = 0, SDH_PREFER, SDH_AVOID };
/* a track's or a file's name that says it is one: SDH, CC or HI as a word (HI in capitals and not for Hindi, whose code
   it is), or the words for it in the languages films are sold in */
static inline int sub_name_sdh(const char *name, const char *lang) {
  static const char *const SAY[] = { "hearing", "impaired",   "sourds",          "malentendant",    "sordos",
                                     "surdos",  "non udenti", "geh\xc3\xb6rlos", "h\xc3\xb6rgesch", "slechthorend" };
  for (const char *c = name; *c; c++) {
    for (size_t i = 0; i < sizeof SAY / sizeof *SAY; i++)
      if (!strncasecmp(c, SAY[i], strlen(SAY[i])))
        return 1;
    if (c > name && isalnum((unsigned char)c[-1]))
      continue;
    size_t n = 0;
    while (isalnum((unsigned char)c[n]))
      n++;
    if ((n == 3 && !strncasecmp(c, "sdh", 3)) || (n == 2 && !strncmp(c, "CC", 2)) ||
        (n == 2 && !strncmp(c, "HI", 2) && !subs_lang_match(lang, "hin")))
      return 1;
  }
  return 0;
}
/* how far one is from what was asked for: 0 as wanted, 1 not */
static inline int sdh_off(int sdh, int mode) {
  return mode == SDH_PREFER ? !sdh : mode == SDH_AVOID ? !!sdh : 0;
}
/* the file's track in a language: a whole one before one of only the forced lines, then as asked about SDH, then the
   first */
static inline const VidTrack *find_embedded_sub(const VidTrack *tracks, int n, const char *want, int mode) {
  int bestOff = 0;
  const VidTrack *best = NULL;
  for (int i = 0; i < n; i++) {
    const VidTrack *track = &tracks[i];
    const char *lang = track->lang;
    if (!*lang || (!strncasecmp(lang, "und", 3) && (!lang[3] || lang[3] == '-' || lang[3] == '_')))
      lang = track->name;
    if (!subs_lang_match(lang, want))
      continue;
    int off = 2 * !!track->forced + sdh_off(track->sdh || sub_name_sdh(track->name, lang), mode);
    if (!best || off < bestOff) {
      best = track;
      bestOff = off;
    }
  }
  return best;
}

static inline const VidTrack *file_first_track(const VidTrack *tracks, int n, const char *want, int mode) {
  const VidTrack *exact = find_embedded_sub(tracks, n, want, mode);
  const char *fallback = subs_lang_fallback(want);
  return exact || !fallback ? exact : find_embedded_sub(tracks, n, fallback, mode);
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

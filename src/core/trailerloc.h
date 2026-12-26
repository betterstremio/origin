/* The language trailers are wanted in (Settings > Playback > Trailer language) and the choice of a trailer in it among
   the videos TMDB lists for a title. Pure: no network, no store (the caller reads the settings), so it is unit-tested.
 */
#ifndef SB_TRAILERLOC_H
#define SB_TRAILERLOC_H
#include <stddef.h>
#include "cJSON.h"

/* the language to look trailers up in, as TMDB writes it: two letters in two[] and, for Portuguese, the region in
   region[]
   ("" when it makes no difference). pref is the setting: "auto" (or empty) follows the audio language (audioOn: "Auto
   audio track" is on, audio its 3-letter code) and, with that off, the app's language (ui, "es", "pt-BR"); a 3-letter
   code or a two-letter one names the language itself. Returns 0 when trailers stay as they are: English, the setting
   "off", or a language TMDB's trailers cannot be asked in (nothing is looked up then) */
int trailerloc_code(const char *pref, int audioOn, const char *audio, const char *ui, char two[3], char region[3]);
/* the best video of a TMDB /videos answer's "results" array in that language: a YouTube trailer (a teaser only when
   there is no trailer), one of the wanted region first, then the official one. Writes its YouTube key and name; 0 when
   none */
int trailerloc_pick(const cJSON *results, const char *two, const char *region, char key[20], char name[64]);
/* the same among the trailers a title's own metadata lists ("trailers", "trailerStreams"): only those the addon marks
   with their language ("lang": "pt" or "pt-BR"), as AIOMetadata does */
int trailerloc_own(const cJSON *meta, const char *two, const char *region, char key[20], char name[64]);
/* the TMDB path that lists a title's videos in a language: kind "movie" or "tv", lang two letters. The region (or "")
   is asked for beside the language: TMDB can take a bare language for its main country's */
void trailerloc_videos_path(const char *kind, int id, const char *lang, const char *region, char *out, size_t cap);
#endif

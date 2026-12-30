#pragma once
#include "cJSON.h"
#include <time.h>

/* Up next's reading of an episode list: the watched mapping and the search for the next episode, done in steps a frame
   can afford. Work is counted in units (a video visited, a string compared) taken from a budget the caller owns. No
   app state: tests/upnext runs it on made-up lists. */

typedef struct {
  char next[80]; /* the video id of the episode to open; empty: none */
  int se, ep;
  /* with no such episode: the first one not seen yet, when it has a name and a date still to come. Not to be played
     before airs; empty (airs 0) otherwise */
  char soon[80];
  int soonSe, soonEp;
  time_t airs;
} UpNextPick;

/* how long until an episode airs, in the viewer's own days (*n: hours or days). A time of midnight UTC is a date
   alone: its day is the one written, and it is never counted in hours. AIRS_NOT: out, or more than AIRS_DAYS_MAX
   days away */
enum { AIRS_NOT, AIRS_HOURS, AIRS_TODAY, AIRS_TOMORROW, AIRS_DAYS };
#define AIRS_DAYS_MAX 14
int sb_airs_in(time_t now, time_t at, int *n);
time_t sb_airs_change(time_t now, time_t at); /* when that answer changes next; 0: it is out */

int sb_video_is_tba(const cJSON *v);
/* the latest valid released or firstAired of an episode, a date alone being midnight UTC */
int sb_video_release_at(const cJSON *v, time_t *out);
int sb_video_out(const cJSON *v, time_t now); /* not one still to air: a date to come, or no date and named TBA */
/* the day it airs where the viewer is, as "2026-12-28" (a date alone: the day written); 0 and "": no date */
int sb_video_air_day(const cJSON *v, char out[16]);

/* a place this far into a film or an episode is its end: it counts as watched, and is nowhere "being watched" */
int sb_at_end(double at, double length);
/* the episode a series goes on with, for Play on its page: the one being watched; else the first not seen after the
   last one watched (as Continue Watching, where one without a date is left out); else one missed before it, one still
   to air, or the first of all. The specials count only when there is nothing else. NULL: no episodes. l may be NULL */
const cJSON *sb_series_next(const cJSON *l, const cJSON *videos, time_t now);

/* The episodes to mark in one go, for flags as sb_watched_map gives them; ids holds one per video, and points into the
   list. Only what has aired is marked as watched.
   before: those not seen before episode vid, in the order a series is watched in (its specials left out). 0 too when
   the one right before it is seen
   season: *on = 1 and those not seen; with all of them seen *on = 0 and every one that is marked. An episode without a
   season belongs to season 0 */
int sb_eps_before(const cJSON *videos, const int *flags, const char *vid, time_t now, const char **ids);
int sb_eps_season(const cJSON *videos, const int *flags, int season, time_t now, const char **ids, int *on);

/* each video's place in the order the watched bitfield counts in, which is stremio-core's: by season and episode, the
   specials (season 0) after the last season, then those without both numbers by release date. An id listed twice has
   one place. *count: how many places. The caller frees it; NULL: no memory */
int *sb_video_order(const cJSON *videos, int *count);
/* the bitfield string for videos[i] watched as flags[i]; the caller frees it. NULL: no memory */
char *sb_watched_bits(const cJSON *videos, const int *flags);
#define EP_ID_MAX 160
/* that string in the place of `was`, what the title holds now. The marks of episodes this list does not have are kept.
   1: *out is the caller's to free, and gone the id of an episode seen that no bit can say any more (empty: none);
   0: `was` has marks that cannot be read in this list: it must stay as it is; -1: no memory */
int sb_watched_replace(const char *was, const cJSON *videos, const int *flags, char **out, char gone[EP_ID_MAX]);
/* two devices' marks of a title made one. base: what both had before (NULL: not known, all the marks of both are
   kept); an episode changed here since then is as here, any other as there. aside[i] (one per video): marked here, and
   to be kept by its id, as the marks there cannot be read in this list. 1, 0: cannot be joined in this list, -1 */
int sb_watched_join(const char *here, const char *there, const char *base, const cJSON *videos, char **out, int *aside,
                    char gone[2][EP_ID_MAX]);
/* flags[i] (zeroed here) for videos[i]: watched per the library item's bitfield, "nvEps" and "watchedEpisodes" */
void sb_watched_map(const cJSON *lit, const cJSON *videos, int *flags);
/* the bitfield string has at least one episode marked (an all-clear one, as unmarking leaves, has none) */
int sb_watched_bits_any(const char *str);

/* One step of finding the episode after the finished one of library item l, from its episode list. 1: done, pick is
   filled (an empty next when there is none); 0: the budget ran out, the cursors are kept and the next call carries on;
   -1: no memory, nothing kept. A title not started yet waits until the budget holds its first
   piece (nothing is kept for it meanwhile). A step never spends more than *work (it stops before a piece that no longer
   fits and waits for a bigger budget); the piece that cannot be split is at most 100000 units. The cursors live
   per title and are used only while lv (the library's version), mrev (the list's) and the list itself are the ones they
   were made for; otherwise the scan starts again. */
int sb_next_scan_step(const cJSON *l, const cJSON *videos, unsigned lv, unsigned mrev, long *work, time_t now,
                      UpNextPick *pick);
void sb_next_scan_forget(const char *id); /* the title's cursors, if any, are dropped */
void sb_next_scan_reset(void); /* all of them */
int sb_next_scans_open(void); /* how many are kept */

#pragma once
#include "cJSON.h"
#include <time.h>

/* Up next's reading of an episode list: the watched mapping and the search for the next episode, done in steps a frame
   can afford. Work is counted in units (a video visited, a string compared) taken from a budget the caller owns. No
   app state: tests/upnext runs it on made-up lists. */

typedef struct {
  char next[80]; /* the video id of the episode to open; empty: none */
  int se, ep;
} UpNextPick;

int sb_video_is_tba(const cJSON *v);
/* the latest valid released or firstAired of an episode, a date alone being midnight UTC */
int sb_video_release_at(const cJSON *v, time_t *out);

/* each video's place in the order the watched bitfield counts in, which is stremio-core's: by season and episode, the
   specials (season 0) after the last season, then those without both numbers by release date. An id listed twice has
   one place. *count: how many places. The caller frees it; NULL: no memory */
int *sb_video_order(const cJSON *videos, int *count);
/* the bitfield string for videos[i] watched as flags[i]; the caller frees it. NULL: no memory */
char *sb_watched_bits(const cJSON *videos, const int *flags);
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

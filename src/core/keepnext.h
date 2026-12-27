#pragma once
#include "cJSON.h"
#include <time.h>

/* The next episodes of a show kept downloaded: which to queue and which to remove now. No app state (core/downloads.c
   has the queue, the settings and the disk): tests/downloads runs it on made-up shows. */

#define KEEP_MAX 5 /* episodes at most */

typedef struct { /* an episode of the show that is in the queue or on the device */
  const char *vid;
  int season, episode;
  int automatic; /* it was queued by this rule, not by the viewer */
  int ready, paused;
  double position; /* the file's own place (s) */
} KeepFile;

typedef struct {
  int keep, deleteWatched, playing; /* playing: the player is open */
  const char (*refused)[80]; /* episodes the viewer deleted: not brought back, and they keep their place in the count */
  int nrefused;
  time_t now;
} KeepRule;

/* add: the videos to queue, in order (they point into videos); drop[i]: files[i] is to go. How many to add */
int keep_plan(const cJSON *lit, const cJSON *videos, const KeepRule *rule, const KeepFile *files, int nfiles,
              const cJSON *add[KEEP_MAX], int *drop);

/* a failed one is tried again after 1, 6 and 24 hours, then left: tries, how often it has failed, the last one at */
int keep_try_again(int tries, time_t at, time_t now);
/* what stays free on a device of this size: a twentieth, from 2 to 8 GB */
long long keep_spare(long long total);

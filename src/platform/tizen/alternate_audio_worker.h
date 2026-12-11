#ifndef SB_TIZEN_ALTERNATE_AUDIO_WORKER_H
#define SB_TIZEN_ALTERNATE_AUDIO_WORKER_H
/* What alternate_audio.c needs from video_tizen.c, and what video_tizen.c calls on it. The state machine runs on the player's
   worker thread; the app's thread only starts, stops and asks for a resync (alternate_audio.h). */
#include <stdbool.h>

/* the TV's player calls the state machine uses (any one may be NULL: tizen_audio_source_available() then says no) */
typedef struct AltPlayerOps {
  int (*create)(void **);
  int (*destroy)(void *);
  int (*set_uri)(void *, const char *);
  int (*set_error_cb)(void *, void (*)(int, void *), void *);
  int (*set_completed_cb)(void *, void (*)(void *), void *);
  int (*prepare_async)(void *, void (*)(void *), void *);
  int (*unprepare)(void *);
  int (*start)(void *);
  int (*stop)(void *);
  int (*pause)(void *);
  int (*set_play_position)(void *, int, bool, void (*)(void *), void *);
  int (*get_play_position)(void *, int *);
  int (*get_state)(void *, int *);
  int (*get_track_count)(void *, int, int *);
  int (*set_volume)(void *, float, float);
  int (*set_audio_only)(void *, bool);
} AltPlayerOps;

typedef struct AltHost {
  double (*now)(void);                              /* seconds, monotonic */
  void (*wake)(void);                               /* nudge the worker: there is something for it */
  int (*resolve)(const char *url, int gen);         /* 1: the final address is being looked up and comes back through alt_source_resolved() */
} AltHost;

/* any thread */
void alt_init(const AltPlayerOps *ops, const AltHost *host);
int alt_request(const char *url, int volume);       /* app's thread; 0 when the address does not fit */
void alt_source_resolved(int gen, const char *url); /* the resolver's thread: the address the worker should open */

/* the worker's thread; the picture's player is `primary`, `playing` says the app shows it playing */
void alt_update(void *primary, unsigned primaryGen, int state, int position, int playing);
void alt_primary_dropped(void *primary);            /* the picture's stream is being closed */
void alt_primary_paused(void);
void alt_primary_seek_begin(void);                  /* just before the picture's seek call (its callback may come at once) */
void alt_primary_seek_issued(void);                 /* the picture's seek call was accepted */
void alt_primary_seek_done(void);                   /* the picture's seek callback (any thread) */
void alt_volume(void *primary, int value);          /* the app's volume: goes to whichever player carries the sound */
#endif

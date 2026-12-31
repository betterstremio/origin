#ifndef SB_SEEKPREVIEW_H
#define SB_SEEKPREVIEW_H
#include <stdint.h>

#define SP_WIDTH 192
#define SP_HEIGHT 108
#define SP_BYTES (SP_WIDTH * SP_HEIGHT * 3)
typedef int (*SpRead)(void *ctx, int64_t offset, unsigned char *dst, int n, int64_t *size);
/* The large layout (#648): a sharper picture for each place, and places this many seconds apart, so that the scene
   beside the one chosen is the next press's and is made once */
#define SP_BIG_WIDTH 480
#define SP_BIG_HEIGHT 270
#define SP_BIG_BYTES (SP_BIG_WIDTH * SP_BIG_HEIGHT * 3)
#define SP_SCENE_S 10
typedef struct SpFile SpFile;
/* libseekpreview's calls (tools/seek-decoder.c), by the names sp_open_v2 and so on */
typedef SpFile *(*SpOpen)(SpRead read, void *ctx); /* the container's head and its index */
typedef int (*SpNeed)(const SpFile *f); /* the memory a picture of it takes, in MB */
typedef int (*SpFrame)(SpFile *f, double seconds, unsigned char *rgb);
typedef int (*SpFrameSized)(SpFile *f, double seconds, int w, int h, unsigned char *rgb);
typedef void (*SpClose)(SpFile *f);
typedef const char *(*SpWhy)(void);

/* What reading a film's head and index, and then each picture, may spend. The reasons are named in the log. */
#define SP_OPEN_MS 8000
#define SP_OPEN_READS 24
#define SP_OPEN_BYTES (8 << 20)
#define SP_BUDGET_MS 2500
#define SP_BUDGET_READS 16
#define SP_BUDGET_BYTES (6 << 20)
/* The free memory (MB) a picture must leave, and what reading the index wants to find */
#define SP_LEAVE_MB 50
#define SP_OPEN_MB 60
/* A queued seek waits for its picture at most this long (s) past its moment, and leaves it on screen this long (ms) */
#define SP_WAIT_S 2.5
#define SP_SHOW_MS 700
/* The picture of a place left behind is finished and shown, unless the seek rests this long (ms) on another */
#define SP_REST_MS 500
/* Until a place has its own picture the nearest one made is shown, from no further than this (s) */
#define SP_NEAR_S 180
/* A slow TV needs a second or two for a picture, and held arrows cross the film in a few: this many (62 KB each) are
   made ahead while the film plays, spread over all of it, at least so far apart (s). From one to the next it takes
   twice the time the last one took, within these two (ms). The last ones made for a seek are kept too (in the large
   layout 380 KB each: 5 MB with the others, and 1 MB of textures). */
#define SP_AHEAD 30
#define SP_AHEAD_STEP 60
#define SP_AHEAD_MIN_MS 1000
#define SP_AHEAD_MS 4000
#define SP_RECENT 8
/* Before those the ones the next press leads to: of every so many seconds, the next two places and the last two passed.
   With one of them on the screen a queued seek waits less (s) for its own. These move on with the film, so a slow
   device makes them only for a while (ms) after the film's start and after a seek; one that takes no longer than this
   (ms) for a picture goes on. */
#define SP_NEXT 4
#define SP_NEXT_STEP 20
#define SP_NEXT_FOR_MS 120000
#define SP_NEXT_FAST_MS 300
#define SP_WAIT_NEAR_S .5
#define SP_KEPT (SP_AHEAD + SP_RECENT + SP_NEXT)
enum { SP_LIM_NONE, SP_LIM_TIME, SP_LIM_READS, SP_LIM_BYTES };
/* The limit the read about to be made (the calls-th of this attempt, after `bytes` bytes) would break, in the order
   the reader checks them; SP_LIM_NONE when it may go ahead */
static inline int sp_limit(int opening, unsigned elapsedMs, int calls, int bytes) {
  return elapsedMs >= (opening ? SP_OPEN_MS : SP_BUDGET_MS)     ? SP_LIM_TIME
         : calls > (opening ? SP_OPEN_READS : SP_BUDGET_READS)  ? SP_LIM_READS
         : bytes >= (opening ? SP_OPEN_BYTES : SP_BUDGET_BYTES) ? SP_LIM_BYTES
                                                                : SP_LIM_NONE;
}
static inline const char *sp_limit_name(int limit) {
  return limit == SP_LIM_TIME    ? "time budget used up"
         : limit == SP_LIM_READS ? "read count used up"
         : limit == SP_LIM_BYTES ? "byte budget used up"
                                 : "no limit";
}
/* Free memory in MB as the platform reports it (-1: unknown, which is let through) against what is needed */
static inline int sp_memory_ok(int freeMb, int needMb) {
  return freeMb < 0 || freeMb >= needMb;
}

/* The place (s) of the k-th picture made ahead in a film of `length` seconds, -1 past its end */
static inline int sp_ahead_place(int k, double length) {
  double step = length > SP_AHEAD * SP_AHEAD_STEP ? length / SP_AHEAD : SP_AHEAD_STEP, at = (k + .5) * step;
  return k >= 0 && k < SP_AHEAD && at < length ? (int)at : -1;
}
static inline unsigned sp_ahead_pause(unsigned tookMs) {
  return tookMs > SP_AHEAD_MS / 2 ? SP_AHEAD_MS : tookMs > SP_AHEAD_MIN_MS / 2 ? 2 * tookMs : SP_AHEAD_MIN_MS;
}
/* The place (s) a press forward from `at` leads to, or nearly (i 0), and the one after it (1); -1 past the end */
static inline int sp_next_place(double at, int i, double length) {
  int p = ((int)(at / SP_NEXT_STEP) + 1 + i) * SP_NEXT_STEP;
  return p < length - 1 ? p : -1;
}
static inline int sp_next_due(unsigned tookMs, unsigned sinceMs) {
  return sinceMs < SP_NEXT_FOR_MS || (tookMs && tookMs <= SP_NEXT_FAST_MS);
}
/* The next one to make: the nearest to `at` whose bit is not in `made`, -1 when none is left */
static inline int sp_ahead_next(unsigned made, double at, double length) {
  int best = -1;
  double far = 0;
  for (int k = 0; k < SP_AHEAD; k++) {
    double d = sp_ahead_place(k, length) - at;
    d = d < 0 ? -d : d;
    if (!(made >> k & 1) && sp_ahead_place(k, length) >= 0 && (best < 0 || d < far)) {
      best = k;
      far = d;
    }
  }
  return best;
}

/* Settings > Playback > Prepare previews before playing (#648): the film waits, loaded and paused, until these many are
   made: all of them, or a third, itself spread over the whole film. They are made without a pause between them, still
   one at a time. The wait ends early after this long in all (ms), this long without a new one (reading the index and
   one picture may take 10.5 s) or this many failures one after the other. */
#define SP_PREP_MS 60000
#define SP_PREP_STUCK_MS 12000
#define SP_PREP_FAILS 3
enum { SP_PREP_OFF, SP_PREP_THIRD, SP_PREP_ALL }; /* the setting */
enum { SP_PREP_WAIT, SP_PREP_DONE, SP_PREP_NONE, SP_PREP_FAILED, SP_PREP_STUCK, SP_PREP_TIME };
/* The next one to make while the film waits: every third, from the second on, then those between; -1 when none is left
 */
static inline int sp_prep_next(unsigned made, double length) {
  static const int from[] = { 1, 0, 2 };
  for (int i = 0; i < 3; i++)
    for (int k = from[i]; k < SP_AHEAD; k += 3)
      if (!(made >> k & 1) && sp_ahead_place(k, length) >= 0)
        return k;
  return -1;
}
/* How many the film waits for */
static inline int sp_prep_goal(int share, double length) {
  int n = 0;
  while (sp_ahead_place(n, length) >= 0)
    n++;
  return share == SP_PREP_ALL || n < 2 ? n : (n + 1) / 3;
}
/* Whether the wait is over, and why. left: one is being made or is still to be tried; never: this film, or this device
   now, can have none; ms: since the wait began; quietMs: since the last new picture */
static inline int sp_prep_state(int done, int goal, int left, int never, int fails, unsigned ms, unsigned quietMs) {
  return never                         ? SP_PREP_NONE
         : done >= goal || !left       ? SP_PREP_DONE
         : fails >= SP_PREP_FAILS      ? SP_PREP_FAILED
         : ms >= SP_PREP_MS            ? SP_PREP_TIME
         : quietMs >= SP_PREP_STUCK_MS ? SP_PREP_STUCK
                                       : SP_PREP_WAIT;
}
/* The film's own loading goes first: no picture is made with less than SP_FILM_S seconds of it ahead, and when it then
   does not grow for SP_FILM_STALL_S (a server that gives one connection only) the film is not made to wait any more */
#define SP_FILM_S 5
#define SP_FILM_STALL_S 10
enum { SP_FILM_OK, SP_FILM_LOW, SP_FILM_STALLED };
typedef struct {
  double at, ahead; /* when what is loaded last grew, and how much there was (at 0: enough) */
} SpLoad;
/* ahead: the seconds loaded past the place, 0 or less where the platform does not say; left: the seconds to the end */
static inline int sp_film_loads(SpLoad *f, double now, double ahead, double left) {
  if (ahead <= 0 || ahead >= SP_FILM_S || ahead >= left - 1) {
    f->at = 0;
    return SP_FILM_OK;
  }
  if (!f->at || ahead > f->ahead + .2) {
    f->at = now;
    f->ahead = ahead;
  }
  return now - f->at >= SP_FILM_STALL_S ? SP_FILM_STALLED : SP_FILM_LOW;
}

/* The scene (its second) of the place `side` presses of `step` seconds from `t` in a film of `len` seconds; -1 where
   there is none, or it is the one of `t` itself */
static inline int sp_scene(double t, int side, int step, double len) {
  double at = t + side * (step < SP_SCENE_S ? SP_SCENE_S : step), last = len > 1 ? len - 1 : 0;
  at = at < 0 ? 0 : at > last ? last : at;
  int s = (int)(at / SP_SCENE_S + .5) * SP_SCENE_S;
  if (s > last)
    s -= SP_SCENE_S;
  return side && s == sp_scene(t, 0, step, len) ? -1 : s;
}

/* Called on the drawing thread. Only an intentional seek asks for a picture of its place. */
#if SB_SEEK_PREVIEW
int seek_preview_available(void);
/* The picture for that place or, until it is made, the nearest there is; seek_preview_at says which second the one last
   given was asked for (-1: none). */
unsigned seek_preview(const char *url, double seconds);
int seek_preview_at(void);
/* The same for the large layout, by sp_scene's seconds: the scene chosen, then the two beside it (-1: none) in the
   order they are to be made once the chosen one has its picture. Gives the chosen one's, or the nearest. */
unsigned seek_preview_scenes(const char *url, const int scene[3]);
unsigned seek_preview_shown(void); /* the picture last given, 0 once the seek is cleared */
unsigned seek_preview_side(int scene); /* the one of a scene beside it, 0 until it is made */
void seek_preview_clear(void);
/* Whether the seek queued to `seconds`, `late` seconds past its moment, is to wait: its picture is being made or is
   next, or has only just come. */
int seek_preview_wait(double seconds, double late);
/* Reads the film's index ahead of the first seek, once, so that its picture comes in time. */
void seek_preview_warm(const char *url);
/* Makes the next picture ahead of a seek, if it is time for one; to be called now and then while the film plays with
   enough of it buffered. `at` is the place it is at. */
void seek_preview_ahead(const char *url, double at, double length);
/* Called every frame while the film waits for its pictures: makes the next one (not while `hold`) and tells how far it
   is, of how many; SP_PREP_WAIT until the wait is over. seek_preview_prepared ends it: with `goOn` the rest are made
   while the film plays (seek_preview_ahead), else none. */
int seek_preview_prepare(const char *url, double length, int share, int hold, int *done, int *goal);
void seek_preview_prepared(int goOn);
/* The film is closed, or another one comes: its connection and index go. */
void seek_preview_end(void);
/* A new play: the log lines below may be written again. */
void seek_preview_begin(void);
/* One "[seek] ..." log line, written once per play for each key (never put an address in it) */
void seek_preview_note(const char *key, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
#else
static inline int seek_preview_available(void) {
  return 0;
}
static inline unsigned seek_preview(const char *url, double seconds) {
  (void)url;
  (void)seconds;
  return 0;
}
static inline int seek_preview_at(void) {
  return -1;
}
static inline unsigned seek_preview_scenes(const char *url, const int scene[3]) {
  (void)url;
  (void)scene;
  return 0;
}
static inline unsigned seek_preview_shown(void) {
  return 0;
}
static inline unsigned seek_preview_side(int scene) {
  (void)scene;
  return 0;
}
static inline void seek_preview_clear(void) {}
static inline int seek_preview_wait(double seconds, double late) {
  (void)seconds;
  (void)late;
  return 0;
}
static inline void seek_preview_warm(const char *url) {
  (void)url;
}
static inline void seek_preview_ahead(const char *url, double at, double length) {
  (void)url;
  (void)at;
  (void)length;
}
static inline int seek_preview_prepare(const char *url, double length, int share, int hold, int *done, int *goal) {
  (void)url;
  (void)length;
  (void)share;
  (void)hold;
  *done = *goal = 0;
  return SP_PREP_NONE;
}
static inline void seek_preview_prepared(int goOn) {
  (void)goOn;
}
static inline void seek_preview_end(void) {}
static inline void seek_preview_begin(void) {}
#define seek_preview_note(...) ((void)0)
#endif
#endif

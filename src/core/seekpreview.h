#ifndef SB_SEEKPREVIEW_H
#define SB_SEEKPREVIEW_H
#include <stdint.h>

#define SP_WIDTH 192
#define SP_HEIGHT 108
#define SP_BYTES (SP_WIDTH * SP_HEIGHT * 3)
typedef int (*SpRead)(void *ctx, int64_t offset, unsigned char *dst, int n, int64_t *size);
typedef struct SpFile SpFile;
/* libseekpreview's calls (tools/seek-decoder.c), by the names sp_open_v2 and so on */
typedef SpFile *(*SpOpen)(SpRead read, void *ctx); /* the container's head and its index */
typedef int (*SpNeed)(const SpFile *f); /* the memory a picture of it takes, in MB */
typedef int (*SpFrame)(SpFile *f, double seconds, unsigned char *rgb);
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
   made ahead while the film plays, spread over all of it, at least so far apart (s) and with this pause (ms) between
   them. The last ones made for a seek are kept too. */
#define SP_AHEAD 30
#define SP_AHEAD_STEP 60
#define SP_AHEAD_MS 4000
#define SP_RECENT 8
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

/* The black bars that are part of the film's picture, found from its small pictures: x0, y0 to x1, y1 is what was ever
   lit. A picture mostly dark says nothing, and one that lights a bar (words in it, another shape for a while) counts */
typedef struct {
  int n, seen; /* the pictures that said something, and all of them */
  int x0, y0, x1, y1;
} SpBars;
#define SP_BARS_N 6 /* so many must agree */
#define SP_BARS_TRY 14 /* and no more than these are made only for it */
static inline void sp_bars_add(SpBars *b, const unsigned char *rgb) {
  int row[SP_HEIGHT] = { 0 }, col[SP_WIDTH] = { 0 }, all = 0, x0 = 0, y0 = 0, x1 = SP_WIDTH, y1 = SP_HEIGHT;
  for (int y = 0; y < SP_HEIGHT; y++)
    for (int x = 0; x < SP_WIDTH; x++, rgb += 3)
      if (rgb[0] > 28 || rgb[1] > 28 || rgb[2] > 28) {
        row[y]++;
        col[x]++;
        all++;
      }
  b->seen++;
  if (all < SP_WIDTH * SP_HEIGHT / 5)
    return;
  while (y0 < SP_HEIGHT && row[y0] < 3)
    y0++;
  while (y1 > y0 && row[y1 - 1] < 3)
    y1--;
  while (x0 < SP_WIDTH && col[x0] < 3)
    x0++;
  while (x1 > x0 && col[x1 - 1] < 3)
    x1--;
  b->x0 = !b->n || x0 < b->x0 ? x0 : b->x0;
  b->y0 = !b->n || y0 < b->y0 ? y0 : b->y0;
  b->x1 = !b->n || x1 > b->x1 ? x1 : b->x1;
  b->y1 = !b->n || y1 > b->y1 ? y1 : b->y1;
  b->n++;
}
/* The bars of a film of w x h: the share of its height above and below what is shown, and of its width at each side
   (the narrower of two that differ: nothing of the film is lost). 0 when it is not known yet */
static inline int sp_bars_of(const SpBars *b, int w, int h, float *high, float *side) {
  *high = *side = 0;
  if (!b || b->n < SP_BARS_N || w <= 0 || h <= 0)
    return 0;
  /* the film's own place in the small picture */
  double k = (double)SP_WIDTH / w < (double)SP_HEIGHT / h ? (double)SP_WIDTH / w : (double)SP_HEIGHT / h, fw = w * k,
         fh = h * k, fx = (SP_WIDTH - fw) / 2, fy = (SP_HEIGHT - fh) / 2;
  double t = b->y0 - fy, u = fy + fh - b->y1, l = b->x0 - fx, r = fx + fw - b->x1;
  t = (u < t ? u : t) / fh;
  l = (r < l ? r : l) / fw;
  *high = t > .02 && t < .3 ? (float)t : 0; /* (a row or two is the edge of the picture; more than that, no film) */
  *side = l > .02 && l < .3 ? (float)l : 0;
  return 1;
}

/* Called on the drawing thread. Only an intentional seek asks for a picture of its place. */
#if SB_SEEK_PREVIEW
int seek_preview_available(void);
/* The picture for that place or, until it is made, the nearest there is; seek_preview_at says which second the one last
   given was asked for (-1: none). */
unsigned seek_preview(const char *url, double seconds);
int seek_preview_at(void);
void seek_preview_clear(void);
/* Whether the seek queued to `seconds`, `late` seconds past its moment, is to wait: its picture is being made or is
   next, or has only just come. */
int seek_preview_wait(double seconds, double late);
/* Reads the film's index ahead of the first seek, once, so that its picture comes in time. */
void seek_preview_warm(const char *url);
/* Makes the next picture ahead of a seek, if it is time for one; to be called now and then while the film plays with
   enough of it buffered. `at` is the place it is at. */
void seek_preview_ahead(const char *url, double at, double length);
/* The film is closed, or another one comes: its connection and index go. */
void seek_preview_end(void);
/* What the film's pictures made so far say of its black bars */
const SpBars *seek_preview_bars(void);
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
static inline void seek_preview_end(void) {}
static inline const SpBars *seek_preview_bars(void) {
  return 0;
}
static inline void seek_preview_begin(void) {}
#define seek_preview_note(...) ((void)0)
#endif
#endif

#ifndef SB_SEEKPREVIEW_H
#define SB_SEEKPREVIEW_H
#include <stdint.h>

#define SP_WIDTH 192
#define SP_HEIGHT 108
#define SP_BYTES (SP_WIDTH * SP_HEIGHT * 3)
typedef int (*SpRead)(void *ctx, int64_t offset, unsigned char *dst, int n, int64_t *size);
typedef int (*SpDecode)(SpRead read, void *ctx, double seconds, unsigned char *rgb);

/* What one preview attempt may spend, and the memory it needs. The reasons are named in the log. */
#define SP_BUDGET_MS 1500
#define SP_BUDGET_READS 16
#define SP_BUDGET_BYTES (3 << 20)
#define SP_MIN_FREE_MB 160
enum { SP_LIM_NONE, SP_LIM_TIME, SP_LIM_READS, SP_LIM_BYTES };
/* The limit the read about to be made (the calls-th of this attempt, after `bytes` bytes) would break, in the order
   the reader checks them; SP_LIM_NONE when it may go ahead */
static inline int sp_limit(unsigned elapsedMs, int calls, int bytes) {
  return elapsedMs >= SP_BUDGET_MS ? SP_LIM_TIME
         : calls > SP_BUDGET_READS ? SP_LIM_READS
         : bytes >= SP_BUDGET_BYTES ? SP_LIM_BYTES
                                    : SP_LIM_NONE;
}
static inline const char *sp_limit_name(int limit) {
  return limit == SP_LIM_TIME    ? "time budget used up"
         : limit == SP_LIM_READS ? "read count used up"
         : limit == SP_LIM_BYTES ? "byte budget used up"
                                 : "no limit";
}
/* Free memory in MB as the platform reports it (-1: unknown, which is let through) */
static inline int sp_memory_ok(int freeMb) {
  return freeMb < 0 || freeMb >= SP_MIN_FREE_MB;
}

/* Called on the drawing thread. Only an intentional seek can start work. */
#if SB_SEEK_PREVIEW
int seek_preview_available(void);
unsigned seek_preview(const char *url, double seconds);
void seek_preview_clear(void);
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
static inline void seek_preview_clear(void) {}
static inline void seek_preview_begin(void) {}
#define seek_preview_note(...) ((void)0)
#endif
#endif

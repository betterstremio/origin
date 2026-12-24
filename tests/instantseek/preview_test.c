/* Exercise the player's gate without a decoder, GPU or network. */
#include "core/seekpreview.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static struct {
  double seekT, hvP;
  int open, started, closing, failed, isTrailer, liveCh, isHls, isP2p, hvOn, pvNoted;
  const char *type;
  struct {
    int conv;
  } dts;
} P;
static const char *setting;
static int buffering, touch, settings_reads, freeMb = 300;
__attribute__((unused)) static int plat_mem_free_mb(void) {
  return freeMb;
}
#if SB_SEEK_PREVIEW
static int available;
static char last[160];
static int notes;
int seek_preview_available(void) {
  return available;
}
void seek_preview_note(const char *key, const char *fmt, ...) {
  (void)key;
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(last, sizeof last, fmt, ap);
  va_end(ap);
  notes++;
}
#endif
enum { VID_BUFFERING = 1 };
static const char *store_get(const char *k, const char *fallback) {
  ++settings_reads;
  assert(!strcmp(k, "seekPreview"));
  return setting ? setting : fallback;
}
static int video_state(void) {
  return buffering;
}
static int form_touch(void) {
  return touch;
}
static double dur(void) {
  return 100;
}
static int live_channel(void) { /* (player.c's asks sb_live_play) */
  return !strcmp(P.type, "tv");
}
#include "preview_time.inc"

static void budget_checks(void) {
  assert(sp_limit(0, 1, 0) == SP_LIM_NONE);
  assert(sp_limit(1499, 16, (3 << 20) - 1) == SP_LIM_NONE);
  assert(sp_limit(1500, 1, 0) == SP_LIM_TIME);
  assert(sp_limit(0, 17, 0) == SP_LIM_READS);
  assert(sp_limit(0, 1, 3 << 20) == SP_LIM_BYTES);
  assert(sp_limit(1500, 17, 3 << 20) == SP_LIM_TIME); /* (the order the reader checks them in) */
  assert(sp_limit(0, 17, 3 << 20) == SP_LIM_READS);
  assert(strcmp(sp_limit_name(SP_LIM_TIME), sp_limit_name(SP_LIM_READS)));
  assert(strcmp(sp_limit_name(SP_LIM_BYTES), sp_limit_name(SP_LIM_NONE)));
  assert(sp_memory_ok(-1) && sp_memory_ok(160) && sp_memory_ok(4096));
  assert(!sp_memory_ok(159) && !sp_memory_ok(0));
  puts("seek previews: budget and memory limits OK");
}

int main(void) {
  budget_checks();
  P.type = "movie";
  P.open = P.started = 1;
  P.seekT = 23;
  assert(preview_time() < 0 && !settings_reads);
#if !SB_SEEK_PREVIEW
  assert(!seek_preview("unused", 23));
  seek_preview_clear();
  seek_preview_begin();
  preview_announce();
  assert(P.pvNoted);
  puts("seek previews: unsupported target skips settings and decoder OK");
#else
  available = 1;
  assert(preview_time() < 0 && settings_reads == 1);
  assert(!notes); /* (the setting is off: nothing to explain) */
  setting = "true";
  assert(preview_time() == 23 && !notes);
  P.isP2p = 1;
  assert(preview_time() < 0 && notes == 1 && !strcmp(last, "preview skipped: torrent (P2P)"));
  P.isP2p = 0;
  P.isHls = 1;
  assert(preview_time() < 0 && !strcmp(last, "preview skipped: HLS"));
  P.isHls = 0;
  P.dts.conv = 1;
  assert(preview_time() < 0 && !strcmp(last, "preview skipped: converted audio"));
  P.dts.conv = 0;
  P.isTrailer = 1;
  assert(preview_time() < 0 && !strcmp(last, "preview skipped: trailer"));
  P.isTrailer = 0;
  P.liveCh = 1;
  assert(preview_time() < 0 && !strcmp(last, "preview skipped: live TV"));
  P.liveCh = 0;
  P.type = "tv";
  assert(preview_time() < 0 && !strcmp(last, "preview skipped: live TV"));
  P.type = "series";
  buffering = 1;
  assert(preview_time() < 0 && !strcmp(last, "preview skipped: buffering"));
  buffering = 0;
  notes = 0;
  P.closing = 1; /* a play that is ending is not explained */
  assert(preview_time() < 0 && !notes);
  P.closing = 0;
  P.seekT = -1;
  assert(preview_time() < 0);
  P.hvOn = 1;
  P.hvP = .25;
  assert(preview_time() == 25);
  touch = 1;
  assert(preview_time() < 0);
  P.seekT = 42;
  assert(preview_time() == 42);
  setting = "false";
  assert(preview_time() < 0);
  puts("seek previews: default off, explicit toggle, input modes and exclusions OK");

  /* the line at the start of a play: on with the memory, or off with the reason; only with the setting on */
  P.type = "movie";
  P.pvNoted = 0;
  setting = "false";
  notes = 0;
  preview_announce();
  assert(P.pvNoted && !notes);
  P.pvNoted = 0;
  setting = "true";
  preview_announce();
  assert(notes == 1 && !strcmp(last, "preview on (300 MB free, needs 160 MB)"));
  preview_announce();
  assert(notes == 1); /* once */
  P.pvNoted = 0;
  P.isP2p = 1;
  preview_announce();
  assert(notes == 2 && !strcmp(last, "preview off: torrent (P2P)"));
  P.isP2p = 0;
  P.pvNoted = 0;
  available = 0;
  preview_announce();
  assert(!strcmp(last, "preview off: preview library not in the app"));
  puts("seek previews: the start-of-play line names the verdict OK");
#endif
}

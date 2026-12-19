/* Exercise the player's gate without a decoder, GPU or network. */
#include "core/seekpreview.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static struct {
  double seekT, hvP;
  int open, started, closing, failed, isTrailer, liveCh, isHls, isP2p, hvOn;
  const char *type;
  struct {
    int conv;
  } dts;
} P;
static const char *setting;
static int buffering, touch, settings_reads;
#if SB_SEEK_PREVIEW
static int available;
int seek_preview_available(void) {
  return available;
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
#include "preview_time.inc"

int main(void) {
  P.type = "movie";
  P.open = P.started = 1;
  P.seekT = 23;
  assert(preview_time() < 0 && !settings_reads);
#if !SB_SEEK_PREVIEW
  assert(!seek_preview("unused", 23));
  seek_preview_clear();
  puts("seek previews: unsupported target skips settings and decoder OK");
#else
  available = 1;
  assert(preview_time() < 0 && settings_reads == 1);
  setting = "true";
  assert(preview_time() == 23);
  P.isP2p = 1;
  assert(preview_time() < 0);
  P.isP2p = 0;
  P.isHls = 1;
  assert(preview_time() < 0);
  P.isHls = 0;
  P.type = "tv";
  assert(preview_time() < 0);
  P.type = "series";
  buffering = 1;
  assert(preview_time() < 0);
  buffering = 0;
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
#endif
}

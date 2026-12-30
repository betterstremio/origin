/* Settings > Appearance > Artwork quality: the picture addresses each choice asks for, and that a choice counts at
   once. Built four times (run.sh): a device that never takes the big sizes by itself, one that always does, and a webOS
   TV without and with the memory for them. */
#include "core/stremio.h"
#include <stdio.h>
#include <string.h>

static const char *quality; /* what the store holds; NULL: never chosen */
static unsigned serial = 1;
#ifndef MEM_MB
#define MEM_MB 1500
#endif
#if SB_IMG_HIQ || (SB_WEBOS && MEM_MB > 2560)
#define AUTO big
#else
#define AUTO small
#endif
const char *store_get(const char *key, const char *fallback) {
  return !strcmp(key, "artQuality") && quality ? quality : fallback;
}
unsigned store_serial(void) {
  return serial;
}
int plat_mem_total_mb(void) {
  return MEM_MB;
}
static void choose(const char *q, int fine) {
  quality = q;
  serial++;
  sb_art_applied(fine);
}

static int bad;
static void eq(int line, const char *got, const char *want) {
  if (!strcmp(got, want))
    return;
  printf("FAIL line %d: %s\n        wanted %s\n", line, got, want);
  bad = 1;
}
static const char *poster(const char *id, const char *address) {
  static char buf[512];
  static Item it;
  memset(&it, 0, sizeof it);
  snprintf(it.id, sizeof it.id, "%s", id);
  snprintf(it.type, sizeof it.type, "movie");
  snprintf(it.poster, sizeof it.poster, "%s", address);
  return sb_poster_of(&it, buf, sizeof buf);
}
static const char *still(const char *address) {
  static char buf[512];
  static Item it;
  memset(&it, 0, sizeof it);
  snprintf(it.id, sizeof it.id, "tt1");
  snprintf(it.type, sizeof it.type, "movie");
  snprintf(it.background, sizeof it.background, "%s", address);
  return sb_bg_small(&it, buf, sizeof buf);
}
#define TM "https://image.tmdb.org/t/p/"
#define MH "https://images.metahub.space/"
static void small(int line) {
  eq(line, poster("tt1", TM "w500/a.jpg"), TM "w342/a.jpg");
  eq(line, poster("tt1", MH "poster/small/tt1/img"), MH "poster/medium/tt1/img");
  eq(line, still(TM "original/a.jpg"), TM "w300/a.jpg");
}
static void big(int line) {
  eq(line, poster("tt1", TM "w342/a.jpg"), TM "w500/a.jpg");
  eq(line, poster("tt1", MH "poster/small/tt1/img"), MH "poster/large/tt1/img");
  eq(line, still(TM "original/a.jpg"), TM "w780/a.jpg");
}
int main(void) {
  AUTO(__LINE__);
  /* a title without an address: what it always was, but for High */
  eq(__LINE__, poster("tt1", ""), MH "poster/medium/tt1/img");
  unsigned rev = sb_art_rev();
  choose("high", 0);
  big(__LINE__);
  eq(__LINE__, poster("tt1", ""), MH "poster/large/tt1/img");
  if (sb_art_rev() == rev) {
    puts("FAIL: the addresses kept from before still count as good");
    bad = 1;
  }
  choose("high", 1); /* a screen where a poster covers more than 500 pixels */
  eq(__LINE__, poster("tt1", TM "w342/a.jpg"), TM "w780/a.jpg");
  choose("low", 0);
  small(__LINE__);
  eq(__LINE__, poster("tt1", "http://an.addon/p.jpg"), "http://an.addon/p.jpg");
  choose("auto", 0);
  AUTO(__LINE__);
  puts(bad ? "artquality: FAILED" : "artquality: ok");
  return bad;
}

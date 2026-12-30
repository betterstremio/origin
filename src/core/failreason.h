/* Why a stream did not play, or stopped: chosen from what is known, with no state of its own (the player puts it into
   words, fail_reason in screens/player.c).

   That this device can't show or play something is only said when something points at the picture or the sound itself:
   a stream that never gave a picture, or a player that names the format. A stream that was playing and stops was not
   refused for its format, whatever its name says. Each platform's player says it in its own way:
   - webOS: its codes, "202 Media Not Found; 203 AV Type Not Founded" (300 to 399: the network); Tizen: "200 ..." and
     "203 ..." in the same words, else the system's own number, "(0xfe6c0026)"
   - Android (Media3): "ERROR_CODE_IO_NETWORK_CONNECTION_FAILED: Source error (...)"
   - Windows and the Mac (mpv): "loading failed", "unrecognized file format" */
#ifndef SB_FAILREASON_H
#define SB_FAILREASON_H
#include "core/best.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
  FAIL_PLAIN, /* nothing more is known */
  FAIL_NO_ANSWER,
  FAIL_CHANNEL_REFUSED,
  FAIL_CHANNEL_OFF,
  FAIL_REFUSED,
  FAIL_NOT_FOUND,
  FAIL_BUSY,
  FAIL_SERVER,
  FAIL_NOT_SENT,
  FAIL_PEERS,
  FAIL_DROPPED,
  /* what the device can do */
  FAIL_AV1,
  FAIL_HEVC10,
  FAIL_DV,
  FAIL_4K,
  FAIL_HDR,
  FAIL_SOUND,
  FAIL_FORMAT,
  FAIL_OPEN
} FailWhy;

#define FAIL_NO_FILM_BYTES 65536 /* smaller than this is no film */
typedef struct {
  const char *said; /* the player's own words, "" when it gave none */
  int pictured; /* this stream's picture was shown */
  int soundOff; /* the player plays the picture without the sound */
  int gaveUp; /* no error and no picture: the wait for it ended */
  int http, status; /* a link whose server was asked, and its answer (0: none came) */
  double size; /* what the server says the file measures, 0 not known */
  int p2p, peers;
  int local; /* a file on this device */
  int live; /* a broadcast */
  const TvCaps *caps; /* NULL: not known, or a computer (mpv plays all of them) */
  const char *label; /* the stream's name, in lower case */
  const char *hdr, *res; /* best_hdr_of and best_res_of of it */
} FailSeen;

static inline int has_word(const char *s, const char *w) {
  const char *p = s;
  size_t n = strlen(w);
  while ((p = strstr(p, w))) {
    int a = p == s || !isalnum((unsigned char)p[-1]), b = !isalnum((unsigned char)p[n]);
    if (a && b)
      return 1;
    p += n;
  }
  return 0;
}
/* one of a TV's codes, "202 Media Not Found; 203 AV Type Not Founded", is within lo..hi */
static inline int tv_code(const char *tv, int lo, int hi) {
  for (const char *p = tv; p && *p; p = strstr(p, "; "), p = p ? p + 2 : NULL) {
    int k = atoi(p);
    if (k >= lo && k <= hi)
      return 1;
  }
  return 0;
}

static inline FailWhy fail_why(const FailSeen *f) {
  const char *tv = f->said, *lab = f->label;
  const TvCaps *c = f->caps;
  int st = f->status;
  if (f->http && st == 0)
    return FAIL_NO_ANSWER;
  if (f->live && st != 429) {
    if (f->http && (st == 401 || st == 403))
      return FAIL_CHANNEL_REFUSED;
    if ((f->http && st >= 400) || !tv[0])
      return FAIL_CHANNEL_OFF;
  }
  if (f->http && st >= 400)
    return st == 401 || st == 403   ? FAIL_REFUSED
           : st == 404 || st == 410 ? FAIL_NOT_FOUND
           : st == 429              ? FAIL_BUSY
           : st >= 500              ? FAIL_SERVER
                                    : FAIL_NOT_SENT;
  /* a web page or a few words in the place of the film: a link that ran out, or a file a debrid service still fetches
     (202). No player can read that, and it says nothing about the formats it knows. (A player that names a format alone
     has read it: a small one is a playlist) */
  int read = !tv_code(tv, 202, 202) &&
             (tv_code(tv, 201, 201) || tv_code(tv, 203, 203) || strstr(tv, "ERROR_CODE_DECODING_FORMAT_"));
  if (f->http && !f->live && !f->pictured &&
      (st == 202 || st == 204 || (!read && f->size > 0 && f->size < FAIL_NO_FILM_BYTES)))
    return FAIL_NOT_SENT;
  if (f->p2p && f->peers < 2)
    return FAIL_PEERS;

  /* the connection. 0x...26: Tizen's PLAYER_ERROR_CONNECTION_FAILED */
  if (strstr(tv, "Network") || strstr(tv, "ERROR_CODE_IO_NETWORK") || strstr(tv, "(0xfe6c0026)") ||
      tv_code(tv, 300, 399))
    return FAIL_DROPPED;
  if (strstr(tv, "ERROR_CODE_IO_BAD_HTTP_STATUS") || strstr(tv, "ERROR_CODE_IO_INVALID_HTTP"))
    return f->live ? FAIL_CHANNEL_OFF : FAIL_NOT_SENT;
  if (strstr(tv, "ERROR_CODE_IO_") || !strcmp(tv, "loading failed")) /* it could not be read, and no more is said */
    return f->pictured && !f->local ? FAIL_DROPPED : f->live ? FAIL_CHANNEL_OFF : FAIL_PLAIN;

  /* the format. A TV adds 203 to "202 Media Not Found" as well: for a stream that was playing that names no format */
  int fresh = !f->pictured, open = tv_code(tv, 202, 202), sound = tv_code(tv, 200, 200),
      type = (tv_code(tv, 201, 201) || tv_code(tv, 203, 203)) && (fresh || !open),
      named = type || strstr(tv, "ERROR_CODE_DECODING_FORMAT_") != NULL;
  if (c && (named || (fresh && !sound))) {
    int hevc = has_word(lab, "x265") || has_word(lab, "h265") || strstr(lab, "h.265") || strstr(lab, "h 265") ||
               has_word(lab, "hevc"),
        hdr = has_word(lab, "hdr") || has_word(lab, "hdr10"),
        ten = strstr(lab, "10bit") || strstr(lab, "10 bit") || strstr(lab, "10-bit") || hdr;
    if (has_word(lab, "av1") && !c->av1)
      return FAIL_AV1;
    if (hevc && ten && !c->hdr)
      return FAIL_HEVC10;
    if (strstr(f->hdr, "DV") && !strstr(f->hdr, "HDR") && !c->dv)
      return FAIL_DV;
    if (f->res && !strcmp(f->res, "4K") && c->maxRes && c->maxRes < 2160)
      return FAIL_4K;
    if ((hdr || strstr(lab, "hdr10+") || has_word(lab, "hlg")) && !c->hdr)
      return FAIL_HDR;
  }
  int noSound = c && ((strstr(lab, "truehd") && !c->truehd) ||
                      ((has_word(lab, "dts") || strstr(lab, "dts-hd") || strstr(lab, "dts-x")) && !c->dts));
  if ((f->soundOff && fresh) || ((f->soundOff || noSound) && (sound || (type && tv_code(tv, 203, 203)))))
    return FAIL_SOUND;
  if (named || (fresh && strstr(tv, "Codec")))
    return FAIL_FORMAT;
  if (fresh && !f->live && (strstr(tv, "ERROR_CODE_PARSING_CONTAINER_UNSUPPORTED") || strstr(tv, "unrecognized file")))
    return FAIL_FORMAT;
  if (open || f->gaveUp)
    return FAIL_OPEN;
  return f->live ? FAIL_CHANNEL_OFF : FAIL_PLAIN;
}
#endif

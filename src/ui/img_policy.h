/* img_policy.h : what the picture loader accepts, as pure functions (tested alone by tests/imgpolicy): which local
   files a file:// address may name, how large a decoded picture may be, what goes first when memory is short, and how
   many of the workers one server may have when it does not answer. */
#ifndef IMG_POLICY_H
#define IMG_POLICY_H
#include <stddef.h>
#include <stdio.h>

#define IMG_MAX_PIXELS (16LL * 1000 * 1000) /* a decoded picture over 16 megapixels (64 MB as RGBA) is refused */
#define IMG_MAX_FILE_BYTES (32L * 1024 * 1024) /* and a local picture file over 32 MB is not read */

/* 1 when a w x h picture may be decoded: both sides positive and w * h at most IMG_MAX_PIXELS (no overflow) */
int img_pixels_ok(long long w, long long h);

/* How far a picture is from what is looked at: the highest goes first when memory is short. The rows between its Home
   row and the focused one count above everything (a picture of no row: 2; no row in focus, -1: none do), then how many
   frames ago it was asked for last */
unsigned img_far_score(int row, int focusRow, unsigned age);

/* How many bytes of decoded pictures may wait for their turn to go up before those not on screen are let go: a third of
   the picture memory, 32 MB at most */
long img_wait_cap(long budget);

/* How many Home rows each way of the focused one keep their pictures however full the memory is: 3 (about 60 MB of
   posters), 2 where there is less than that. Not 1: a press of Down brings the second one on screen */
int img_rows_kept(long budget);

/* Compare normalized final paths and require the file to be below an allowed root. */
int img_file_allowed(const char *path, const char *const *roots, int n);

/* About what decoding a w x h picture takes while it runs, in bytes: the pixels, and for a progressive JPEG every
   coefficient of the picture as well (measured: 199 MB for 16 megapixels, against 44 MB for a plain one of 8) */
long long img_decode_bytes(const unsigned char *data, size_t len, long long w, long long h);
/* what the decodes at work may take together; a larger one works alone */
#define IMG_DECODE_ROOM (128LL * 1024 * 1024)

/* Open a regular file, validate its final path, then return a stream owning that same handle. */
FILE *img_open_local(const char *path, const char *const *roots, int n);

/* 1 when `url` names a local file ("file://"), 0 for anything else (an http address, a data URI) */
int img_url_is_file(const char *url);

/* A picture server that takes the requests and never answers must not keep the others' pictures away. Times in seconds.
   While it answers a server may have every worker (nearly all posters come from one or two); one that keeps us waiting
   never has the last free thread, and one that timed out twice is left alone for a while */
#define IMG_LATE_S 3.0 /* a request without its picture for this long keeps us waiting */
#define IMG_REST_S 60.0 /* how long a server that never answered is left alone, while others do */
#define IMG_REST_SHORT_S                                                                            \
  10.0 /* and one that has answered before (it may be a few of its pictures), or when none does (it \
          may be our own network): back at any moment */
typedef struct {
  unsigned host; /* img_url_host, 0: a free place */
  int answered; /* it has given an answer (any: a 404 is one) */
  int missed; /* time-outs since the last one, of requests made after it */
  double heardAt, restUntil;
} ImgHost;

/* the server a picture comes from, as a number (never 0) */
unsigned img_url_host(const char *url);

/* May one more picture be asked of it? running: its requests under way, late: those of them past IMG_LATE_S; workers:
   how many load at once (late ones do not count there: two threads more take their place) */
int img_host_room(const ImgHost *h, int running, int late, int workers, double now);

/* A request made at `began` has ended, with an answer or without; othersAt: when any server answered last. 1 when the
   server is left alone from now on, until h->restUntil */
int img_host_ended(ImgHost *h, int answer, double began, double now, double othersAt);

/* a picture's address as addons and playlists write it, made one that can be asked for: no blanks around it, those
   inside it as %20, "//host/..." with https */
void img_url_mend(const char *url, char *out, size_t cap);

/* the first picture of an animated WebP, which the decoder takes by itself: where it starts in data and its length.
   0: not an animated one */
int img_webp_first(const unsigned char *data, size_t len, size_t *at, size_t *n);

/* 1 when a decoded picture (RGBA) shows nothing: a "no picture" dot, or clear all over */
int img_is_blank(const unsigned char *rgba, int w, int h);
#endif

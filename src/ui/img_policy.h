/* img_policy.h : what the picture loader accepts, as pure functions (tested alone by tests/imgpolicy): which local
   files a file:// address may name, how large a decoded picture may be, and how many of the workers one server may have
   when it does not answer. */
#ifndef IMG_POLICY_H
#define IMG_POLICY_H
#include <stddef.h>
#include <stdio.h>

#define IMG_MAX_PIXELS (16LL * 1000 * 1000) /* a decoded picture over 16 megapixels (64 MB as RGBA) is refused */
#define IMG_MAX_FILE_BYTES (32L * 1024 * 1024) /* and a local picture file over 32 MB is not read */

/* 1 when a w x h picture may be decoded: both sides positive and w * h at most IMG_MAX_PIXELS (no overflow) */
int img_pixels_ok(long long w, long long h);

/* Compare normalized final paths and require the file to be below an allowed root. */
int img_file_allowed(const char *path, const char *const *roots, int n);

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
#endif

/* img_policy.h : what the picture loader accepts, as pure functions (tested alone by tests/imgpolicy): which local
   files a file:// address may name, and how large a decoded picture may be. */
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

/* a picture's address as addons and playlists write it, made one that can be asked for: no blanks around it, those
   inside it as %20, "//host/..." with https */
void img_url_mend(const char *url, char *out, size_t cap);

/* the first picture of an animated WebP, which the decoder takes by itself: where it starts in data and its length.
   0: not an animated one */
int img_webp_first(const unsigned char *data, size_t len, size_t *at, size_t *n);

/* 1 when a decoded picture (RGBA) shows nothing: a "no picture" dot, or clear all over */
int img_is_blank(const unsigned char *rgba, int w, int h);
#endif

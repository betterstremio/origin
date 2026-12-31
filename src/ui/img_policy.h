/* img_policy.h : what the picture loader accepts, as pure functions (tested alone by tests/imgpolicy): which local
   files a file:// address may name, how large a decoded picture may be, and what goes first when memory is short. */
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
#endif

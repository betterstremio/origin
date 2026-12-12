/* img_policy.h : what the picture loader accepts, as pure functions (tested alone by tests/imgpolicy): which local
   files a file:// address may name, and how large a decoded picture may be. */
#ifndef IMG_POLICY_H
#define IMG_POLICY_H
#include <stddef.h>

#define IMG_MAX_PIXELS (16LL * 1000 * 1000) /* a decoded picture over 16 megapixels (64 MB as RGBA) is refused */
#define IMG_MAX_FILE_BYTES (32L * 1024 * 1024) /* and a local picture file over 32 MB is not read */

/* 1 when a w x h picture may be decoded: both sides positive and w * h at most IMG_MAX_PIXELS (no overflow) */
int img_pixels_ok(long long w, long long h);

/* 1 when `path` (what follows "file://") may be read: it is absolute, has no ".." part, and lies inside one of the n
   folders in `roots` (themselves absolute and already resolved: the app's asset folder and its picture cache). Both are
   compared with '\' as '/', and without regard to case on Windows. The caller resolves symbolic links first. */
int img_file_allowed(const char *path, const char *const *roots, int n);

/* 1 when `url` names a local file ("file://"), 0 for anything else (an http address, a data URI) */
int img_url_is_file(const char *url);
#endif

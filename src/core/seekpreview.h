#ifndef SB_SEEKPREVIEW_H
#define SB_SEEKPREVIEW_H
#include <stdint.h>

#define SP_WIDTH 192
#define SP_HEIGHT 108
#define SP_BYTES (SP_WIDTH * SP_HEIGHT * 3)
typedef int (*SpRead)(void *ctx, int64_t offset, unsigned char *dst, int n, int64_t *size);
typedef int (*SpDecode)(SpRead read, void *ctx, double seconds, unsigned char *rgb);

/* Called on the drawing thread. Only an intentional seek can start work. */
#if SB_SEEK_PREVIEW
int seek_preview_available(void);
unsigned seek_preview(const char *url, double seconds);
void seek_preview_clear(void);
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
#endif
#endif

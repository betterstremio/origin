/* img_blur.h : a picture made too soft to tell what is in it (img_get_shaped's FIT_BLUR), a pure function of pixels,
   tested by tests/contain */
#ifndef IMG_BLUR_H
#define IMG_BLUR_H
#include <stdlib.h>
#include <string.h>

/* one line of n pixels (`step` bytes apart): each the mean of the 2r+1 around it, the ends repeated */
static inline void blur_line(unsigned char *p, int n, size_t step, int r, unsigned char *tmp) {
  int d = 2 * r + 1;
  for (int c = 0; c < 4; c++) {
    long sum = (long)p[c] * (r + 1);
    for (int i = 1; i <= r; i++)
      sum += p[(size_t)(i < n ? i : n - 1) * step + c];
    for (int i = 0; i < n; i++) {
      tmp[i] = (unsigned char)(sum / d);
      int in = i + r + 1 < n ? i + r + 1 : n - 1, out = i - r > 0 ? i - r : 0;
      sum += p[(size_t)in * step + c] - p[(size_t)out * step + c];
    }
    for (int i = 0; i < n; i++)
      p[(size_t)i * step + c] = tmp[i];
  }
}
/* rgba (w x h) softened in place: three passes of a box a twelfth of its width to each side, which look like a round
   blur. 0: no memory, and the picture must not be shown */
static inline int img_blur(unsigned char *px, int w, int h) {
  if (!px || w < 1 || h < 1)
    return 0;
  int r = w / 12 > 1 ? w / 12 : 1;
  unsigned char *tmp = malloc((size_t)(w > h ? w : h));
  if (!tmp)
    return 0;
  for (int pass = 0; pass < 3; pass++) {
    for (int y = 0; y < h; y++)
      blur_line(px + (size_t)y * w * 4, w, 4, r, tmp);
    for (int x = 0; x < w; x++)
      blur_line(px + (size_t)x * 4, h, (size_t)w * 4, r, tmp);
  }
  free(tmp);
  return 1;
}
#endif

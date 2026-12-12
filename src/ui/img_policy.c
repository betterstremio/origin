#include "ui/img_policy.h"
#include <string.h>

int img_pixels_ok(long long w, long long h) {
  if (w <= 0 || h <= 0 || w > IMG_MAX_PIXELS || h > IMG_MAX_PIXELS)
    return 0;
  return w * h <= IMG_MAX_PIXELS;
}

int img_url_is_file(const char *url) {
  return url && !strncmp(url, "file://", 7);
}

static char norm(char c) {
  if (c == '\\')
    return '/';
#ifdef _WIN32
  if (c >= 'A' && c <= 'Z')
    return (char)(c + 32);
#endif
  return c;
}
static int is_abs(const char *p) {
  if (p[0] == '/' || p[0] == '\\')
    return 1;
  return ((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z')) && p[1] == ':' && (p[2] == '/' || p[2] == '\\');
}

int img_file_allowed(const char *path, const char *const *roots, int n) {
  if (!path || !is_abs(path))
    return 0;
  for (const char *s = path; *s;) { /* no ".." part, whatever the separator */
    if (norm(s[0]) == '.' && s[1] == '.' && (!s[2] || norm(s[2]) == '/') && (s == path || norm(s[-1]) == '/'))
      return 0;
    s++;
  }
  for (int i = 0; i < n; i++) {
    const char *r = roots[i];
    size_t rl = r ? strlen(r) : 0;
    while (rl > 1 && (r[rl - 1] == '/' || r[rl - 1] == '\\'))
      rl--; /* (a root's own trailing slash) */
    if (rl < 2 || !is_abs(r))
      continue; /* (no root at all, or "/": every file) */
    size_t k = 0;
    while (k < rl && norm(path[k]) == norm(r[k]))
      k++;
    if (k == rl && norm(path[rl]) == '/' && path[rl + 1])
      return 1;
  }
  return 0;
}

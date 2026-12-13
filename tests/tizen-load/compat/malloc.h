/* A stand-in for glibc's <malloc.h> on a machine without one. */
#ifndef TIZEN_LOAD_COMPAT_MALLOC_H
#define TIZEN_LOAD_COMPAT_MALLOC_H
#include <stdlib.h>
static inline void *memalign(size_t align, size_t size) {
  void *p = NULL;
  return posix_memalign(&p, align, size) ? NULL : p;
}
#endif

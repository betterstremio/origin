#ifndef SB_FILE_READ_H
#define SB_FILE_READ_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

/* Seekable files only. The caller owns the buffer. The extra NUL is excluded from length. */
static inline char *file_read_all(const char *path, size_t limit, size_t *length) {
  if (length)
    *length = 0;
  FILE *f = fopen(path, "rb");
  if (!f)
    return NULL;
  long end = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
  if (end < 0 || (uintmax_t)end > limit || (uintmax_t)end >= SIZE_MAX || fseek(f, 0, SEEK_SET)) {
    fclose(f);
    return NULL;
  }
  size_t n = (size_t)end;
  char *data = malloc(n + 1);
  int ok = data && fread(data, 1, n, f) == n && !ferror(f);
  if (fclose(f) || !ok) {
    free(data);
    return NULL;
  }
  data[n] = 0;
  if (length)
    *length = n;
  return data;
}
#endif

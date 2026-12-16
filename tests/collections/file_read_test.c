#include "core/file_read.h"
#include <assert.h>
#include <string.h>

int main(int argc, char **argv) {
  assert(argc == 2);
  size_t len = 42;
  assert(!file_read_all(argv[1], 10, &len) && !len);
  FILE *f = fopen(argv[1], "wb");
  assert(f && !fclose(f));
  char *data = file_read_all(argv[1], 0, &len);
  assert(data && !len && !data[0]);
  free(data);
  f = fopen(argv[1], "wb");
  assert(f && fwrite("a\0b", 1, 3, f) == 3 && !fclose(f));
  data = file_read_all(argv[1], 3, &len);
  assert(data && len == 3 && !memcmp(data, "a\0b", 4));
  free(data);
  assert(!file_read_all(argv[1], 2, &len) && !len);
  assert(!remove(argv[1]));
  return 0;
}

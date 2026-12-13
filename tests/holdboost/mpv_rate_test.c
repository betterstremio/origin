#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { R_OTHER = 2, MPV_FORMAT_DOUBLE = 5 };
static int handle, initialized, commands, result;
static void *H = &handle;
static double rateWanted = 1, applied;
static int ready(void) {
  return initialized;
}
static int set_property(void *h, uint64_t tag, const char *name, int format, void *value) {
  assert(h == H && tag == R_OTHER && !strcmp(name, "speed") && format == MPV_FORMAT_DOUBLE);
  commands++;
  if (result >= 0)
    applied = *(double *)value;
  return result;
}
static const char *error_string(int error) {
  assert(error == -5);
  return "test error";
}
static struct {
  int (*set_property_async)(void *, uint64_t, const char *, int, void *);
  const char *(*error_string)(int);
} M = { set_property, error_string };
#include "platform_rate.inc"

int main(void) {
  assert(video_set_rate(1.5f) && rateWanted == 1.5 && commands == 0);
  initialized = 1;
  assert(video_set_rate(2) && commands == 1 && applied == 2);
  assert(video_set_rate(.75f) && commands == 2 && applied == .75);
  result = -5;
  assert(!video_set_rate(1) && commands == 3 && applied == .75);
  return 0;
}

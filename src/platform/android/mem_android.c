#include "platform/mem.h"
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

/* Android's onTrimMemory (running low or worse) and onLowMemory (MainActivity, plat_android.c) come before it ends an
   app that holds too much. The memory guard (main.c) reads plat_mem_free_mb every 2 s and lets go of pictures when it
   is short, so for the 8 seconds after a warning the answer is "none": the guard sees it on its next look and the
   pictures go at once */
#define WARN_NS 8000000000ull
static _Atomic uint64_t warnAt;
static uint64_t now_ns(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}
void plat_mem_warning(void) {
  atomic_store(&warnAt, now_ns() | 1);
}

/* a small read of a kernel file (no disk): fine once every few seconds on the main thread */
int plat_mem_free_mb(void) {
  uint64_t w = atomic_load(&warnAt);
  if (w && now_ns() - w < WARN_NS)
    return 0;
  FILE *f = fopen("/proc/meminfo", "r");
  if (!f)
    return -1;
  char line[128];
  long kb = -1;
  while (fgets(line, sizeof line, f))
    if (sscanf(line, "MemAvailable: %ld kB", &kb) == 1)
      break;
  fclose(f);
  return kb < 0 ? -1 : (int)(kb / 1024);
}
void plat_mem_self(int *rssMb, int *swapMb) {
  *rssMb = *swapMb = -1;
  FILE *f = fopen("/proc/self/status", "r");
  if (!f)
    return;
  char line[128];
  long kb;
  while (fgets(line, sizeof line, f)) {
    if (sscanf(line, "VmRSS: %ld kB", &kb) == 1)
      *rssMb = (int)(kb / 1024);
    else if (sscanf(line, "VmSwap: %ld kB", &kb) == 1)
      *swapMb = (int)(kb / 1024);
  }
  fclose(f);
}

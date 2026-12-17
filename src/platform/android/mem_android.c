#include "platform/mem.h"
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

/* Keep trim notifications queued until the foreground frame loop can release cached pictures. */
#define WARN_NS 8000000000ull
static _Atomic int warningPending;
static _Atomic uint64_t trimAt;
static uint64_t now_ns(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}
void plat_mem_warning(void) {
  atomic_store(&warningPending, 1);
}

int plat_mem_warning_take(void) {
  if (!atomic_exchange(&warningPending, 0))
    return 0;
  atomic_store(&trimAt, now_ns());
  return 1;
}

/* a warning taken in the last 8 s: the frame loop's guard keeps trimming for that long. Kept apart from
   plat_mem_free_mb: Android warns every time the app goes to the back, and the P2P engine chooses its profile once from
   the free memory, so a film started just after coming back got the smallest one for its whole run */
int plat_mem_trim_recent(void) {
  uint64_t w = atomic_load(&trimAt);
  return w && now_ns() - w < WARN_NS;
}

/* a small read of a kernel file (no disk): fine once every few seconds on the main thread */
int plat_mem_free_mb(void) {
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

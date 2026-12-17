/* The system's trim warning on Android (platform/android/mem_android.c): it stays pending until the frame loop takes
   it, however long that is (the app can be in the back for minutes, with no frame loop running), and it is taken once.
 */
#include "platform/mem.h"
#include <stdio.h>
#include <time.h>

static int fails;
#define CHECK(c, ...)                     \
  do {                                    \
    if (!(c)) {                           \
      printf("FAIL line %d: ", __LINE__); \
      printf(__VA_ARGS__);                \
      printf("\n");                       \
      fails++;                            \
    }                                     \
  } while (0)

int main(void) {
  CHECK(plat_mem_trim_recent() == 0, "a trim window before any warning");
  CHECK(plat_mem_warning_take() == 0, "a warning before any was reported");
  /* reported while the app is in the back: nothing takes it, and no time passing drops it */
  plat_mem_warning();
  struct timespec t = { 0, 300 * 1000000L };
  nanosleep(&t, NULL);
  plat_mem_free_mb(); /* the guard's other call does not take it either */
  CHECK(plat_mem_warning_take() == 1, "the pending warning was lost");
  CHECK(plat_mem_warning_take() == 0, "one warning taken twice");
  /* several reports before a frame are one warning */
  plat_mem_warning();
  plat_mem_warning();
  plat_mem_warning();
  CHECK(plat_mem_warning_take() == 1 && plat_mem_warning_take() == 0, "reports not merged into one warning");
  /* once taken, the guard keeps trimming for a while, so it keeps the cache small; the free memory others read (the P2P
     engine's profile) stays the real figure */
  CHECK(plat_mem_trim_recent() == 1, "no trim window after a warning");
  CHECK(plat_mem_free_mb() != 0, "free memory reads 0 after a trim");
  /* a report that comes in during that time is still taken */
  plat_mem_warning();
  CHECK(plat_mem_warning_take() == 1, "a warning during the window was lost");
  if (fails) {
    printf("%d FAILED\n", fails);
    return 1;
  }
  printf("androidmem: ok\n");
  return 0;
}

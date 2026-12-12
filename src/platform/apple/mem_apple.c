/* Memory on macOS, iOS and tvOS: what the machine can still give (free, inactive and purgeable pages: what it hands out
   before it compresses or swaps), and this process's resident size. */
#include "platform/mem.h"
#include <mach/mach.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <time.h>

/* iOS and tvOS: the system sends a warning before it ends an app that holds too much, and gives no swap to wait it out.
   The memory guard (main.c) reads plat_mem_free_mb every 2 s and lets go of pictures when it is short, so for the 8
   seconds after a warning the answer is "none": the guard sees it on its next look and the pictures go at once, which
   it would otherwise do only when this app's own size passed its share (30% of the RAM) */
#define WARN_NS 8000000000ull
static _Atomic uint64_t warnAt;
void plat_mem_warning(void) {
  atomic_store(&warnAt, clock_gettime_nsec_np(CLOCK_UPTIME_RAW) | 1);
}

int plat_mem_free_mb(void) {
  const char *e = getenv("SB_MEMFREE"); /* development: act like a TV short of memory */
  if (e)
    return atoi(e);
  uint64_t w = atomic_load(&warnAt);
  if (w && clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - w < WARN_NS)
    return 0;
  vm_statistics64_data_t v;
  mach_msg_type_number_t n = HOST_VM_INFO64_COUNT;
  vm_size_t page;
  if (host_page_size(mach_host_self(), &page) != KERN_SUCCESS ||
      host_statistics64(mach_host_self(), HOST_VM_INFO64, (host_info64_t)&v, &n) != KERN_SUCCESS)
    return -1;
  return (int)(((uint64_t)v.free_count + v.inactive_count + v.purgeable_count) * page >> 20);
}
void plat_mem_self(int *rssMb, int *swapMb) {
  mach_task_basic_info_data_t i;
  mach_msg_type_number_t n = MACH_TASK_BASIC_INFO_COUNT;
  *rssMb = task_info(mach_task_self(), MACH_TASK_BASIC_INFO, (task_info_t)&i, &n) == KERN_SUCCESS
               ? (int)(i.resident_size >> 20)
               : -1;
  *swapMb = -1;
}

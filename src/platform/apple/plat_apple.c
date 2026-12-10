/* What every Apple package (macOS, iOS, tvOS) answers the same way: the thread's priority, the RAM total, the user's
   language and region, the system random numbers, and the calls only webOS has (no-ops here). What differs per
   device is in src/platform/<macos|ios|tvos>/plat_*.c. */
#include "platform/plat.h"
#include <CoreFoundation/CoreFoundation.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysctl.h>
#include <unistd.h>

/* Background QoS is not a lower priority but a different machine: efficiency cores only, with its disk and network
   throttled. At nice 10 it held the picture workers (what is on screen) and posters filled 3-12x slower than at
   Utility. Only the truly deferrable (nice 15: the encoder, store writes) go there; the rest is Utility, as Windows
   only lowers the priority */
void plat_thread_background(int nice) {
  if (nice > 0)
    pthread_set_qos_class_self_np(nice >= 15 ? QOS_CLASS_BACKGROUND : QOS_CLASS_UTILITY, 0);
}
int plat_mem_total_mb(void) {
  if (getenv("SB_MEMMB"))
    return atoi(getenv("SB_MEMMB")); /* development: act like a small device */
  static int cached; /* the RAM total does not change: read once it reads (a failed read is tried again next time) */
  int mb = __atomic_load_n(&cached, __ATOMIC_RELAXED);
  if (mb > 0)
    return mb;
  uint64_t m = 0;
  size_t n = sizeof m;
  mb = sysctlbyname("hw.memsize", &m, &n, NULL, 0) == 0 ? (int)(m >> 20) : 0;
  if (mb > 0)
    __atomic_store_n(&cached, mb, __ATOMIC_RELAXED);
  return mb;
}
static int cf_str(CFStringRef s, char *out, int cap) {
  return s && CFStringGetCString(s, out, cap, kCFStringEncodingUTF8);
}
#if SB_WINDOWED
/* the region set in System Settings > General > Language & Region: the picks' region (Top 10, where titles stream)
   follows it */
const char *plat_country(void) {
  static char cc[4];
  static int done;
  if (done)
    return cc[0] ? cc : NULL;
  done = 1;
  CFLocaleRef l = CFLocaleCopyCurrent();
  char b[8] = "";
  if (l && cf_str(CFLocaleGetValue(l, kCFLocaleCountryCode), b, sizeof b) && strlen(b) == 2)
    snprintf(cc, sizeof cc, "%s", b);
  if (l)
    CFRelease(l);
  return cc[0] ? cc : NULL;
}
#endif
static char locale[32];
/* the first of the user's preferred languages ("en-GB") */
const char *plat_ui_locale(void) {
  if (!locale[0]) {
    CFArrayRef a = CFLocaleCopyPreferredLanguages();
    if (a && CFArrayGetCount(a) > 0)
      cf_str(CFArrayGetValueAtIndex(a, 0), locale, sizeof locale);
    if (a)
      CFRelease(a);
  }
  return locale[0] ? locale : NULL;
}
char *plat_luna_call(const char *uri, const char *payload, int timeoutMs) {
  (void)uri;
  (void)payload;
  (void)timeoutMs;
  return NULL;
}
unsigned long plat_luna_subscribe(const char *uri, const char *payload, PlatLunaCb cb, void *ud) {
  (void)uri;
  (void)payload;
  (void)cb;
  (void)ud;
  return 0;
}
void plat_luna_cancel(unsigned long handle) {
  (void)handle;
}
void plat_luna_pump(void) {}
int plat_luna_send(const char *uri, const char *payload) {
  (void)uri;
  (void)payload;
  return 0;
}
int plat_random(void *buf, int n) {
  if (n < 0)
    return 0;
  arc4random_buf(buf, (size_t)n);
  return 1;
}

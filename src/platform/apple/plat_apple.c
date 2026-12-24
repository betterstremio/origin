/* What every Apple package (macOS, iOS, tvOS) answers the same way: the thread's priority, the RAM total, the user's
   language and region, the system random numbers, and the calls only webOS has (no-ops here). What differs per
   device is in src/platform/<macos|ios|tvos>/plat_*.c. */
#include "platform/plat.h"
#include "platform/apple/loctag.h"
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
/* the region set in System Settings > General > Language & Region: the picks' region (Top 10, where titles stream)
   follows it */
static const char *region_set(char *cc, size_t cap) {
  CFLocaleRef l = CFLocaleCopyCurrent();
  char b[8] = "";
  cc[0] = 0;
  if (l && cf_str(CFLocaleGetValue(l, kCFLocaleCountryCode), b, sizeof b) && strlen(b) == 2)
    snprintf(cc, cap, "%s", b);
  if (l)
    CFRelease(l);
  return cc[0] ? cc : NULL;
}
#if SB_WINDOWED
const char *plat_country(void) {
  static char cc[4];
  static int done;
  if (!done) {
    done = 1;
    region_set(cc, sizeof cc);
  }
  return cc[0] ? cc : NULL;
}
#endif
static char locale[32];
/* the first of the user's preferred languages, as "en-GB" (loctag.h: a script or a numeric region is dropped; no region
   in it: the one set in the system) */
const char *plat_ui_locale(void) {
  if (!locale[0]) {
    CFArrayRef a = CFLocaleCopyPreferredLanguages();
    char tag[48] = "", cc[4];
    if (a && CFArrayGetCount(a) > 0)
      cf_str(CFArrayGetValueAtIndex(a, 0), tag, sizeof tag);
    if (a)
      CFRelease(a);
    loctag_normalise(tag, region_set(cc, sizeof cc), locale, sizeof locale);
  }
  return locale[0] ? locale : NULL;
}
/* the hour as the system writes it ("j": the locale's, with the 24-Hour Time switch of Settings > General > Date & Time
   on iOS and tvOS, and of Date & Time on a Mac): "HH" 24 hours, "h a" 12 */
int plat_clock_24h(void) {
  CFLocaleRef l = CFLocaleCopyCurrent();
  CFStringRef f = l ? CFDateFormatterCreateDateFormatFromTemplate(NULL, CFSTR("j"), 0, l) : NULL;
  char s[32] = "";
  int r = -1;
  if (cf_str(f, s, sizeof s)) {
    for (const char *p = s; *p && r < 0; p++)
      if (*p == 'H' || *p == 'k')
        r = 1;
      else if (*p == 'h' || *p == 'K')
        r = 0;
  }
  if (f)
    CFRelease(f);
  if (l)
    CFRelease(l);
  return r;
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

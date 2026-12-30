/* A date without an hour is midnight UTC. Cinemeta gives the episodes of a season that comes out on one day a second
   more each (00:00:01, 00:00:02 ...): these are dates alone too, not hours. An hour is told in whole five minutes. */
#ifndef SB_DATEONLY_H
#define SB_DATEONLY_H
#include <time.h>
static inline int date_only(time_t at) {
  long s = (long)(((at % 86400) + 86400) % 86400);
  return s < 3600 && (s < 300 || s % 300);
}
#endif

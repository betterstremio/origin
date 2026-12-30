/* How old a copy kept on the disk is, by the device's clock. A TV without a clock of its own can start in any year, and
   what it keeps then is from the future once the clock is right: such a copy would never be asked for again. More than
   a day ahead (a time zone set wrong is less) is taken for old. */
#ifndef SB_AGE_H
#define SB_AGE_H
#include <time.h>
#define AGE_AHEAD 86400
#define AGE_CLOCK 1700000000 /* (November 2023: before it the clock is the one that is wrong, not the copy) */
static inline int age_ahead(long long at) {
  long long now = (long long)time(NULL);
  return now > AGE_CLOCK && at - now > AGE_AHEAD;
}
static inline int age_over(long long at, long long max) {
  return (long long)time(NULL) - at > max || age_ahead(at);
}
#endif

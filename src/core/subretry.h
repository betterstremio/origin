#ifndef SB_SUBRETRY_H
#define SB_SUBRETRY_H

/* One retry per selected file. The player resets this on a new selection, including Off.
   A negative deadline means the retry was already dispatched. */
static inline int sub_retry_schedule(double *at, double now, int status) {
  if (*at || !(status == 0 || status == 408 || status == 500 || status == 502 || status == 503 || status == 504))
    return 0;
  *at = now + (status >= 500 ? 2.0 : 0.5);
  return 1;
}
static inline int sub_retry_due(double *at, double now) {
  if (*at <= 0 || now < *at)
    return 0;
  *at = -1;
  return 1;
}
#endif

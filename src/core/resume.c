#include "core/resume.h"
#include <math.h>

#define TAIL_SEC 30

int resume_sane(double sec) {
  return isfinite(sec) && sec > 0 && sec <= 7 * 86400.0;
}
double resume_kept(double place, double length) {
  if (!resume_sane(place) || place <= 5)
    return 0;
  return length > 0 && (place >= length - TAIL_SEC || place > length * 0.95) ? 0 : place;
}
int resume_unread(double place, double length, double now) {
  return now > 0 && now * 2 < fmax(place, length);
}
double resume_fit(double place, double length, double now) {
  if (!resume_sane(place))
    return 0;
  if (!(now > 0) || place < now - TAIL_SEC || resume_unread(place, length, now))
    return place;
  if (length > now && (place >= now || length > now + TAIL_SEC))
    return place < length ? place * now / length : 0;
  return place < now ? place : 0; /* (another source chosen in the last seconds of one as long) */
}

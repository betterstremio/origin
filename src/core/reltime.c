#include "core/reltime.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int two_digits(const char *p) {
  return isdigit((unsigned char)p[0]) && isdigit((unsigned char)p[1]) ? (p[0] - '0') * 10 + (p[1] - '0') : -1;
}
static int parse_offset(const char *p, long *off) {
  int sign = *p++ == '-' ? -1 : 1;
  int hh = two_digits(p), mm = 0;
  if (hh < 0 || hh > 14)
    return 0;
  p += 2;
  int colon = *p == ':';
  p += colon;
  if (colon || isdigit((unsigned char)*p)) {
    mm = two_digits(p);
    if (mm < 0 || mm > 59)
      return 0;
    p += 2;
  }
  if (isdigit((unsigned char)*p))
    return 0;
  *off = sign * (hh * 3600L + mm * 60L);
  return 1;
}
int sb_parse_release(const char *r, time_t *out) {
  struct tm tm;
  memset(&tm, 0, sizeof tm);
  if (!r || strlen(r) < 10 || sscanf(r, "%d-%d-%d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday) != 3 || tm.tm_year < 1900 ||
      tm.tm_mon < 1 || tm.tm_mon > 12 || tm.tm_mday < 1 || tm.tm_mday > 31)
    return 0;
  tm.tm_year -= 1900;
  tm.tm_mon -= 1;
  long off = 0;
  const char *p = r + 10;
  int used = 0;
  if ((*p == 'T' || *p == ' ') && sscanf(p + 1, "%d:%d%n", &tm.tm_hour, &tm.tm_min, &used) == 2) {
    p += 1 + used;
    if (*p == ':') {
      tm.tm_sec = atoi(++p);
      while (isdigit((unsigned char)*p))
        p++;
    }
    if (*p == '.')
      while (isdigit((unsigned char)*++p))
        ;
    if ((*p == '+' || *p == '-') && !parse_offset(p, &off))
      return 0;
  }
  *out = timegm(&tm) - (time_t)off;
  return 1;
}

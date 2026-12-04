#pragma once
#include <time.h>

/* An episode's release time: "YYYY-MM-DD", or "YYYY-MM-DD" + 'T' or ' ' + "HH:MM[:SS[.fff]]" + "Z" or a "+HH", "+HH:MM"
   or "+HHMM" offset (or the minus forms). A date alone, or a time without an offset, is UTC. 0 for anything else. */
int sb_parse_release(const char *r, time_t *out);

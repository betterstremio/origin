#pragma once
#include <stddef.h>

/* The clock's 12 or 24 hours: the system's own setting where the platform tells it (plat_clock_24h), else the
   region of its locale. 12 hours is written "9:48" with no AM/PM, as the TV launchers do. */
int clock_12h_for_locale(const char *loc); /* "en-US", "en_CA.UTF-8": 1 where 12 hours is the custom, else 0 */
int clock_12h(void); /* asked once; SB_CLOCK=12 or 24 for development */
void clock_hm(char *out, size_t cap, int hour, int min); /* "21:48" or "9:48" */
void clock_hour(char *out, size_t cap, int hour); /* "21" or "9" */

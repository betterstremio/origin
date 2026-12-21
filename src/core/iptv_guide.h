#pragma once
#include <stddef.h>
#include <time.h>

typedef struct IptvGuide IptvGuide;
IptvGuide *iptv_guide_read(const unsigned char *body, size_t len, time_t now);
void iptv_guide_free(IptvGuide *guide);
/* Upcoming shows, including one in progress, in local time. */
int iptv_schedule(const IptvGuide *guide, const char *id, time_t now, char *out, size_t cap, int limit);
int iptv_show_at(const IptvGuide *guide, const char *id, time_t now, int pos, char *out, size_t cap);

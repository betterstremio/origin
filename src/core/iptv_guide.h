#pragma once
#include <stddef.h>
#include <time.h>

typedef struct IptvGuide IptvGuide;
IptvGuide *iptv_guide_read(const unsigned char *body, size_t len, time_t now);
void iptv_guide_free(IptvGuide *guide);
/* the text of a guide made small for the disk (gzip, which iptv_guide_read takes too); NULL when it is over cap */
unsigned char *iptv_guide_pack(const unsigned char *body, size_t len, size_t cap, size_t *n);
/* Upcoming shows, including one in progress, in local time. */
int iptv_schedule(const IptvGuide *guide, const char *id, time_t now, char *out, size_t cap, int limit);
int iptv_show_at(const IptvGuide *guide, const char *id, time_t now, int pos, char *out, size_t cap);
/* The shows of a channel that end after from, in order, at most max. The titles point into the guide: copy them before
   it is read again or freed. */
typedef struct {
  const char *title;
  time_t start, stop;
} IptvShow;
int iptv_guide_shows(const IptvGuide *guide, const char *id, time_t from, IptvShow *out, int max);
/* what the guide says of a channel's show that starts then, as much as fits: 1, or 0 when it says nothing */
int iptv_guide_desc(const IptvGuide *guide, const char *id, time_t start, char *out, size_t cap);

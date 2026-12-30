#pragma once
#include <stddef.h>
#include <stdint.h>
#include <time.h>

typedef struct IptvGuide IptvGuide;
IptvGuide *iptv_guide_read(const unsigned char *body, size_t len, time_t now);
void iptv_guide_free(IptvGuide *guide);
/* A guide taken in as it is downloaded, plain or gzip, so that one of any size is read to its end: a provider's is
   often 50 to 200 MB of text, for thousands of channels the playlist does not have. Of the next day and a half it keeps
   the programmes of the channels asked for (keys: iptv_guide_key of their ids, sorted; n 0: every channel), with their
   titles and what is said of them, as a small guide that iptv_guide_read takes. */
typedef struct IptvSieve IptvSieve;
uint64_t iptv_guide_key(const char *id);
IptvSieve *iptv_sieve_new(const uint64_t *keys, int n, time_t now);
/* of a guide in several languages, the texts in this one (two letters) are kept; without it the first of each */
void iptv_sieve_lang(IptvSieve *s, const char *lang);
int iptv_sieve_add(IptvSieve *s, const unsigned char *p, size_t n); /* 0: nothing more is wanted of it */
unsigned char *iptv_sieve_end(IptvSieve *s,
                              size_t *len); /* the small guide (free it), NULL when it is empty; s is freed */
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

/* Which stream of a fresh addon answer is the one remembered earlier (Resume last stream), and its state now: the cached
   flag and the label words saved when the stream was chosen go stale (a debrid file that was still downloading then is
   in the cloud now), so the saved copy takes the fresh answer's. */
#ifndef SB_STREAMID_H
#define SB_STREAMID_H
#include "core/stremio.h"

/* a plain http(s) link: neither P2P nor YouTube nor an externalUrl (the only entries with a cached flag) */
int sb_stream_is_debrid_link(const Stream *s);
/* the same file from the same addon: the info hash in both links when they carry one, else the file name, else the
   link's path (no query: tokens and expiries change). P2P and YouTube entries never match (they have no cached flag). */
int sb_stream_same(const Stream *a, const Stream *b);
/* old takes the fresh title and cached state when fresh is the same stream; 1 when anything changed */
int sb_stream_refresh(Stream *old, const Stream *fresh);
/* refresh from the first item that is the same stream: it decides, later look-alikes are ignored; 1 when changed */
int sb_stream_refresh_first(Stream *old, const Stream *items, int n);
#endif

/* Which stream of a fresh addon answer is the one remembered earlier (Resume last stream), and its state now: the cached
   flag and the label words saved when the stream was chosen go stale (a debrid file that was still downloading then is
   in the cloud now), so the saved copy takes the fresh answer's. */
#ifndef SB_STREAMID_H
#define SB_STREAMID_H
#include "core/stremio.h"

/* the same file from the same addon: the info hash in both links when they carry one, else the file name, else the
   link's path (no query: tokens and expiries change). P2P and YouTube entries never match (they have no cached flag). */
int sb_stream_same(const Stream *a, const Stream *b);
/* old takes the fresh title and cached state when fresh is the same stream; 1 when anything changed */
int sb_stream_refresh(Stream *old, const Stream *fresh);
#endif

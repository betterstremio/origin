/* The TV guide an addon gives for a whole catalogue of channels (its manifest's behaviorHints.epgProvider, a "tv"
   catalogue that takes the extra "date"): one request for a day's programmes instead of the details of each channel.
   Main thread only. */
#ifndef SB_ADDON_GUIDE_H
#define SB_ADDON_GUIDE_H
#include "core/livetv.h"
#include "core/stremio.h"

/* the channels of this catalogue are in view: its guide is asked for when it is due (at first, then every 15 minutes).
   1 while the first answer is still out: nobody needs to ask for one channel's programmes yet */
int addon_guide_seen(const CatalogDef *d, time_t now);
/* what the guides say of a channel from now on, in order: how many shows, up to max. addon_guide_has: whether that is
   any */
int addon_guide_shows(const char *id, time_t now, LiveShow *out, int max);
int addon_guide_has(const char *id, time_t now);
unsigned addon_guide_gen(void); /* changes with every answer */
#endif

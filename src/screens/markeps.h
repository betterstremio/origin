/* Marking many episodes at once, always behind a question: a whole season, or what comes before an episode. */
#ifndef SB_MARKEPS_H
#define SB_MARKEPS_H
#include "core/stremio.h"
/* the episode was just marked as watched by hand: with episodes before it not marked, offers to mark them too. Not when
   the one right before it is marked: somebody is going through them one by one, or left the others out on purpose */
void markeps_earlier(const Item *ep);
/* asks to mark all of a season's aired episodes as watched, or as unwatched when they all are; it: the series */
void markeps_season(const Item *it, int season);
#endif

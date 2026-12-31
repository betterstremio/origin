/* "Choose artwork" on a title's page: a panel over its foot with the posters, backgrounds and logos TMDB has for the
   title, in three tabs. The page above shows a choice at once. Asked with the viewer's TMDB key. */
#ifndef SB_ARTPICK_H
#define SB_ARTPICK_H
#include "core/stremio.h"
int artpick_can(const char *type,
                const char *id); /* TMDB can be asked about this title, or it has a choice to take back */
void artpick_show(const Item *it); /* it: the title as its page has it, with its own pictures */
#endif

/* Live TV on a TV or a computer, laid out as an IPTV app: the categories in a column, the channels of one in a list
   (logo, name, what is on now and what comes next), the focused channel's details beside it, and a programme guide
   (the channels in view against the next hours). The rows are the Live TV board's (screens/board.c); phones keep
   theirs (screens/phone_live.c), on the same programmes. */
#ifndef SB_LIVELIST_H
#define SB_LIVELIST_H
#include "core/stremio.h"
#include <time.h>
/* what a channel shows at a moment (the player's title and bar): 0 when its guide does not say */
int livelist_now(const char *type, const char *id, time_t at, char *title, size_t cap, time_t *start, time_t *stop);
void livelist_draw(void);
int livelist_key(int k);
void livelist_tick(float dt);
void livelist_open(const Item *it); /* OK on a channel: it plays at once (one that is a list of videos: its page) */
int livelist_on_category(void); /* the highlight is on a category, not on a channel */
/* for the phone's list too: what is on. The shows of a channel not over yet, in order; they stay as they are while
   fewer than 40 other channels are asked for */
#include <time.h>
typedef struct {
  time_t start, stop;
  char title[88];
} LiveShow;
int livelist_shows(const Item *it, time_t now, const LiveShow **out);
/* a category's title "Sports Â· My playlist": its name, and where it comes from ("" when it does not say) */
void livelist_title(const char *title, char *name, size_t cap, const char **from);
#endif

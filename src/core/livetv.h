/* Live TV's arithmetic, apart from anything drawn or fetched (tests/livetv): what is on, the chips over the channels
   and the order of the rows, and where an arrow takes the focus among rows of cards. */
#ifndef SB_LIVETV_H
#define SB_LIVETV_H
#include <stddef.h>
#include <time.h>

typedef struct {
  time_t start, stop;
  char title[88];
} LiveShow;
/* puts a show into a list kept in order of its start; full (max), the latest goes. The new count */
int live_show_put(LiveShow *s, int n, int max, const char *title, time_t start, time_t stop);
/* a channel's shows in order: the one on at that moment and the first one after it, or NULL (some may be over) */
const LiveShow *live_on_now(const LiveShow *s, int n, time_t now);
const LiveShow *live_up_next(const LiveShow *s, int n, time_t now);
float live_progress(time_t start, time_t stop, time_t now); /* 0..1 of the way through it */

/* a row's title "Sports · My playlist": its name, and where it comes from ("" when it does not say). The name may have
   a " · " of its own ("ES · Sports"), so the last one parts them; live_title_make leaves none in where it comes from,
   and cuts a name that is too long rather than that */
void live_title_make(char *out, size_t cap, const char *name, const char *from);
void live_title(const char *title, char *name, size_t cap, const char **from);

/* The chips: All, the favourites (when there are any), then each category once, in the order of the rows. Rows of one
   name (two playlists with Sports) share a chip */
typedef struct {
  const char *title;
  int fav; /* a row of favourites */
} LiveCat;
enum { LIVE_CHIP_ALL, LIVE_CHIP_FAV, LIVE_CHIP_CAT };
typedef struct {
  int kind;
  char name[96]; /* a category's (the others are named by who draws them) */
} LiveChip;
int live_chips(const LiveCat *c, int n, LiveChip *out, int max, int *chipOf); /* chipOf[i]: row i's chip */
/* the rows a chip shows, the favourites first: their places in c */
int live_rows(const LiveCat *c, const int *chipOf, int n, int chip, int *out);

/* an arrow among rows of cards. count[s]: a row's cards. cols 0: each row is one line, moving up or down keeps to the
   place that row was left at (*col -1); else each is laid out in lines of cols. dir: 'l' 'r' 'u' 'd'. 1 moved, 0 the
   end that way, -1 up from the first line */
int live_move(const int *count, int n, int cols, int *s, int *col, int dir);
#endif

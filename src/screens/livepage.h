/* A channel's page on a TV or a computer, laid out as the film and series page: the logo and name, where it is from,
   Watch live and the other buttons (screens/detail.c keeps them, and the page's place among the screens), its programme
   guide as cards, and the other channels of the category it was opened from. A phone's is in phone_live.c. */
#ifndef SB_LIVEPAGE_H
#define SB_LIVEPAGE_H
#include "core/livetv.h"
#include "core/stremio.h"
void livepage_open(const char *id); /* a page starts (the same channel again: its place is kept) */
void livepage_tick(const Item *it, int inside, float dt); /* inside: the focus is below the buttons */
/* it: the channel; desc: what its addon says of it; cover: the logo's plate at the side (Settings > Title page shows);
   btns draws the row of buttons at the origin, its left at lx. Returns where that row stands */
float livepage_draw(const Item *it, const char *desc, int cover, void (*btns)(float lx, int rtl));
void livepage_desc(const Item *it, const LiveShow *s, char *out, size_t cap); /* what its guide says of a show */
int livepage_desc_cut(const char *desc); /* the page shows only its start */
int livepage_enter(void); /* Down from the buttons: 1 when there is something below */
int livepage_in(void); /* the focus is still there (a guide that ran out gives it back) */
int livepage_key(int k); /* below them: 1 taken, -1 back up to the buttons, 0 not for the page */
const Item *livepage_focused(void); /* the other channel with the focus, or NULL */
int livepage_origin(float *x, float *y);
void detail_below(void); /* (detail.c) the pointer went below the buttons */
#endif

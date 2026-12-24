/* Live TV on a TV or a computer, laid out as an IPTV app: the categories in a column, the channels of one in a list
   (logo, name, what is on now and what comes next), the focused channel's details beside it, and a programme guide
   (the channels in view against the next hours). The rows are the Live TV board's (screens/board.c); phones keep
   theirs. */
#ifndef SB_LIVELIST_H
#define SB_LIVELIST_H
void livelist_draw(void);
int livelist_key(int k);
void livelist_tick(float dt);
#endif

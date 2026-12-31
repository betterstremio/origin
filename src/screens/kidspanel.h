/* The parent's panel of a Kids profile, after the right PIN: another profile, the age limit, Live TV, a new PIN, or no
   longer a Kids profile. Whatever closes it ends the parent's turn, a minute without a key too. */
#ifndef SB_KIDSPANEL_H
#define SB_KIDSPANEL_H
void kidspanel_show(void); /* nothing without the PIN (device_kids_parent) */
void kidspanel_end(int remade); /* the parent's turn is over; new limits: the pages are made again, unless they were */
#endif

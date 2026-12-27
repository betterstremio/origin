/* Keeping this TV in step with the account: the library and the addon list a moment after start, both again when the
   app comes back to the front, when the computer slept and when its window was left for a while, the library every few
   minutes while the remote rests and the addons about every hour, and the board on screen rebuilt in place whenever
   something changed. */
#ifndef SB_SYNC_H
#define SB_SYNC_H
void sync_init(void); /* at start, before the first screen */
void sync_tick(void);
void sync_away_tick(void); /* webOS-only delayed artwork purge while the main loop is idle */
void sync_after_switch(void);
void sync_addons_again(void); /* the addons asked for again, the boards made again when they changed */
double sync_library_awaited(void); /* back after a while, and the account has not answered yet (the library may be old):
                                      for how many seconds; below 0: it has */
void sync_home_changed(void); /* Nuvio's Home settings changed: Home rebuilds in a pause of the remote */
/* another profile is in use: its addons and library brought up to date, boards rebuilt if they changed */ /* once a
                                                                                                              frame
                                                                                                            */
#endif

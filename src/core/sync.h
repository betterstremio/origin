/* Keeping this TV in step with the account: the library and the addon list a moment after start, the
   library again when the app comes back to the front and every few minutes while the remote rests, and the
   board on screen rebuilt in place whenever something changed. */
#ifndef SB_SYNC_H
#define SB_SYNC_H
void sync_init(void); /* at start, before the first screen */
void sync_tick(void);
void sync_away_tick(void); /* webOS-only delayed artwork purge while the main loop is idle */
void sync_after_switch(void);
void sync_addons_again(void); /* the addons asked for again, the boards made again when they changed */
void sync_addons_came(void); /* the account's addons changed: said, and the boards made again */
void sync_home_changed(void); /* Nuvio's Home settings changed: Home rebuilds in a pause of the remote */
/* another profile is in use: its addons and library brought up to date, boards rebuilt if they changed */ /* once a
                                                                                                              frame
                                                                                                            */
#endif

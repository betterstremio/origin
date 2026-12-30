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
/* "Try again" on a title that no addon is asked for: one may have been installed since, on a phone or a computer, so
   the account is asked for its addons first. 1: cb(ud) is called once, a moment later: when they have come, or after a
   few seconds without an answer. 0: nothing to wait for (an addon does offer its streams). One place per cb: a newer
   wait takes the place of its last one */
int sync_addons_first(const char *type, const char *vid, void (*cb)(void *ud), void *ud);
void sync_home_changed(void); /* Nuvio's Home settings changed: Home rebuilds in a pause of the remote */
/* another profile is in use: its addons and library brought up to date, boards rebuilt if they changed */ /* once a
                                                                                                              frame
                                                                                                            */
#endif

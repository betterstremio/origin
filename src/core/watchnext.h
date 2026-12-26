/* The launcher's own row of films to go on with (SB_WATCH_NEXT in target.h; Android TV's "Play Next" / "Continue
   watching"): the first titles of Continue Watching. It is on the screen without the app, so it holds only what the
   app's Home would show whoever opens it now: nothing while "Who's watching?" or a PIN comes first, in Kids mode,
   signed out, or with the setting off. */
#ifndef SB_WATCHNEXT_H
#define SB_WATCHNEXT_H
void watchnext_tick(int away); /* every frame, and once more as the app leaves (away: at once) */
#endif

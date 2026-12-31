/* The app's one clock for "how long since", and noticing that time went by while the app did not run (a computer that
   slept). SDL_GetTicks has 32 bits and starts again at 0 after 49.7 days: a difference of two of its values, kept in 32
   bits, is right all the same, but a moment kept as seconds, or compared with < and >=, is not. Such a moment comes
   from here. (SDL_GetTicks64 needs SDL 2.0.18; the LG TVs' own SDL can be older.) */
#ifndef SB_CLOCK_H
#define SB_CLOCK_H
/* seconds since the app started, as SDL_GetTicks counts them but never going back; any thread, after a first call on
   the main one */
double clock_now(void);

/* Called every frame with time(NULL) and clock_now(): 1 when more than a minute went by since the last call. On a Mac
   and Linux only the wall clock says so (theirs stand still in a sleep), on Windows both do. A wall clock set forward
   by hand or by the network looks the same, and costs one request; set back, nothing. */
#define CLOCK_GAP_S 60
typedef struct {
  double wall, mono;
} ClockGap;
int clock_gap(ClockGap *g, double wall, double mono);
#endif

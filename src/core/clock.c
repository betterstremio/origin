#include "core/clock.h"
#include <SDL2/SDL_timer.h>

double clock_now(void) {
  static double freq, start; /* (seconds, where SDL_GetTicks is 0) */
  static Uint64 base;
  Uint64 c = SDL_GetPerformanceCounter(); /* (64 bits, in SDL since 2.0.0, from the clock SDL_GetTicks reads) */
  if (!freq) {
    base = c;
    start = SDL_GetTicks() / 1000.0;
    freq = (double)SDL_GetPerformanceFrequency();
  }
  return c > base ? start + (double)(c - base) / freq : start;
}

int clock_gap(ClockGap *g, double wall, double mono) {
  int gap = g->wall > 0 && (wall - g->wall > CLOCK_GAP_S || mono - g->mono > CLOCK_GAP_S);
  g->wall = wall;
  g->mono = mono;
  return gap;
}

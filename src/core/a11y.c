#include "core/a11y.h"
#include "platform/plat.h"
#include <SDL2/SDL.h>
#include <stdio.h>
#include <string.h>

#if SB_SCREEN_READER
static int on, checked;
static Uint32 askedAt;
static char cur[512], said[512];
static Uint32 curAt;
static int seen; /* a11y_focus was called since the last tick */
int a11y_on(void) {
  Uint32 now = SDL_GetTicks();
  if (!checked || now - askedAt >= 3000) { /* (it can be switched on and off while the app runs) */
    checked = 1;
    askedAt = now;
    int was = on;
    on = plat_screen_reader() != 0;
    if (on != was)
      fprintf(stderr, "[a11y] screen reader %s\n", on ? "on" : "off");
  }
  return on;
}
void a11y_focus(const char *words) {
  if (!words || !*words || !a11y_on())
    return;
  seen = 1;
  if (strncmp(words, cur, sizeof cur - 1)) {
    snprintf(cur, sizeof cur, "%s", words);
    curAt = SDL_GetTicks();
  }
}
void a11y_tick(void) {
  if (!seen) { /* the focus is on nothing named: coming back to the same item reads it again */
    cur[0] = said[0] = 0;
    return;
  }
  seen = 0;
  /* a quarter of a second on it: holding an arrow down does not read every card it passes */
  if (cur[0] && strcmp(cur, said) && SDL_GetTicks() - curAt >= 250) {
    snprintf(said, sizeof said, "%s", cur);
    plat_announce(said);
  }
}
#else
int a11y_on(void) {
  return 0;
}
void a11y_focus(const char *words) {
  (void)words;
}
void a11y_tick(void) {}
#endif

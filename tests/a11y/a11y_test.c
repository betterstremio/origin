/* core/a11y.c: words read out once when the focus has held them a moment, nothing while no screen reader runs, and the
   same item read again after the focus was on nothing named */
#define SB_SCREEN_READER 1
#include "../../src/core/a11y.c"
#include <assert.h>

static Uint32 clock_ms = 1000;
static int reader = 1, nsaid;
static char last[512];
Uint32 SDL_GetTicks(void) {
  return clock_ms;
}
int plat_screen_reader(void) {
  return reader;
}
void plat_announce(const char *utf8) {
  nsaid++;
  snprintf(last, sizeof last, "%s", utf8);
}
static void frame(const char *words, Uint32 ms) { /* one drawn frame: the tick, then the screen naming its focus */
  clock_ms += ms;
  a11y_tick();
  if (words)
    a11y_focus(words);
}

int main(void) {
  frame("Home", 16);
  frame("Home", 100);
  assert(nsaid == 0); /* not yet: a quarter of a second first */
  frame("Home", 200);
  frame("Home", 16);
  assert(nsaid == 1 && !strcmp(last, "Home"));
  for (int i = 0; i < 20; i++)
    frame("Home", 16);
  assert(nsaid == 1); /* once */
  frame("Shows", 16);
  frame("Movies", 100); /* passed over quickly: not read */
  frame("Movies", 300);
  frame("Movies", 16);
  assert(nsaid == 2 && !strcmp(last, "Movies"));
  frame(NULL, 16);
  frame(NULL, 16); /* the focus on nothing named */
  frame("Movies", 16);
  frame("Movies", 300);
  frame("Movies", 16);
  assert(nsaid == 3); /* back on it: read again */
  char description[600];
  memset(description, 'x', sizeof description - 1);
  description[sizeof description - 1] = 0;
  frame(description, 16);
  frame(description, 150);
  frame(description, 150);
  frame(description, 300);
  assert(nsaid == 4 && strlen(last) == sizeof last - 1);
  char wide[600]; /* 3-byte characters past the buffer: cut before the one that does not fit, not inside it */
  for (int i = 0; i + 3 < (int)sizeof wide; i += 3)
    memcpy(wide + i, "\xe3\x81\x82", 3), wide[i + 3] = 0;
  frame(wide, 16);
  frame(wide, 300);
  frame(wide, 16);
  assert(nsaid == 5 && strlen(last) == 510 && !memcmp(last + 507, "\xe3\x81\x82", 3));
  frame(wide, 300); /* the same words, cut the same way: not read again */
  frame(wide, 16);
  assert(nsaid == 5);
  reader = 0;
  clock_ms += 5000;
  frame("Search", 16);
  frame("Search", 300);
  frame("Search", 16);
  assert(nsaid == 5); /* no reader: nothing */
  puts("all passed");
  return 0;
}

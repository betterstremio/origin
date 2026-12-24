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
/* the words, cut to the buffer at a character's start: a cut through a character is invalid UTF-8, which
   [NSString stringWithUTF8String:] refuses (nothing read) */
static void copy_whole_chars(char *to, size_t cap, const char *from) {
  size_t n = strlen(from);
  if (n >= cap) {
    n = cap - 1;
    size_t j = n;
    while (j > 0 && ((unsigned char)from[j - 1] & 0xC0) == 0x80)
      j--; /* back to the last character's first byte */
    if (j > 0) {
      unsigned char c = (unsigned char)from[j - 1];
      size_t len = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
      if (j - 1 + len > n)
        n = j - 1; /* that character does not fit: it goes */
    }
  }
  memcpy(to, from, n);
  to[n] = 0;
}
void a11y_focus(const char *words) {
  if (!words || !*words || !a11y_on())
    return;
  seen = 1;
  char w[sizeof cur];
  copy_whole_chars(w, sizeof w, words);
  if (strcmp(w, cur)) {
    memcpy(cur, w, sizeof cur);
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

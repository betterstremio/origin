#include "core/keys.h"
#include <SDL.h>
#include <stdio.h>
#include <string.h>

#include "tizen_keys.inc"

static int fails;
static void want(const char *name, int k) {
  SDL_Keycode sym = SDLK_UNKNOWN;
  for (size_t i = 0; i < sizeof KEYS / sizeof *KEYS; i++)
    if (!strcmp(KEYS[i].name, name))
      sym = KEYS[i].key;
  SDL_KeyboardEvent e;
  memset(&e, 0, sizeof e);
  e.keysym.sym = sym;
  int got = sym == SDLK_UNKNOWN ? K_NONE : plat_map_key(&e);
  if (got != k) {
    printf("  %-22s key %d, wanted %d: FAIL\n", name, got, k);
    fails++;
  }
}
static void page(const char *url, const char *id) { /* id NULL: not a video's page */
  char got[12] = "";
  int is = yt_page_id(url, got);
  if (is != (id != NULL) || strcmp(got, id ? id : "")) {
    printf("  %s gives \"%s\": FAIL\n", url ? url : "(none)", got);
    fails++;
  }
}
int main(void) {
  page("https://www.youtube.com/watch?v=M7lc1UVf-VE", "M7lc1UVf-VE");
  page("https://www.youtube.com/watch?v=M7lc1UVf-VE&t=10", "M7lc1UVf-VE");
  page("https://www.youtube.com/watch?v=M7lc1UVf-V", NULL);
  page("https://www.youtube.com/watch?v=M7lc1UVf-VE2", NULL);
  page("https://www.youtube.com/watch?v=M7lc1UV'-VE", NULL); /* (the id goes into a page of ours: letters only) */
  page("https://www.youtube.com/watch?v=", NULL);
  page("https://example.com/watch?v=M7lc1UVf-VE", NULL);
  page("", NULL);
  page(NULL, NULL);
  want("Left", K_LEFT);
  want("XF86Back", K_BACK);
  want("XF86AudioPlayPause", K_PLAYPAUSE);
  want("XF86RaiseChannel", K_CH_UP);
  want("XF86Yellow", K_YELLOW);
  /* Next / Previous and the chapter keys (the host reserves them, Program.cs): the player's next episode, or the one
     before */
  want("XF86AudioNext", K_NEXT_EP);
  want("XF86NextChapter", K_NEXT_EP);
  want("MediaTrackNext", K_NEXT_EP);
  want("XF86AudioPrev", K_PREV_EP);
  want("XF86PreviousChapter", K_PREV_EP);
  want("MediaTrackPrevious", K_PREV_EP);
  puts(fails ? "tizenkeys: FAILED" : "tizenkeys: ok");
  return fails != 0;
}

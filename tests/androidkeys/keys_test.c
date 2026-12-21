#include "core/keys.h"
#include <SDL.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

SDL_bool SDL_IsTextInputActive(void) { return SDL_FALSE; }
#include "android_map_key.inc"

int main(void) {
  SDL_KeyboardEvent key = { 0 };
  key.keysym.scancode = SDL_SCANCODE_EJECT;
  assert(plat_map_key(&key) == K_PLAY);
  key.keysym.scancode = SDL_SCANCODE_MENU; /* SDL's name for KEYCODE_MENU: the card's menu */
  key.keysym.sym = SDLK_MENU;
  assert(plat_map_key(&key) == K_MENU);
  key.keysym.sym = 0;
  key.keysym.scancode = SDL_SCANCODE_UNKNOWN;
  key.keysym.sym = SDLK_EJECT;
  assert(plat_map_key(&key) == K_PLAY);
  key.keysym.scancode = SDL_SCANCODE_AUDIOPLAY;
  key.keysym.sym = SDLK_AUDIOPLAY;
  assert(plat_map_key(&key) == K_PLAYPAUSE);
  puts("androidkeys: ok");
  return 0;
}

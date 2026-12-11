#ifndef SB_GAMEPAD_H
#define SB_GAMEPAD_H

#include <SDL2/SDL.h>

void gamepad_init(void);
void gamepad_device_changed(void);
void gamepad_update(SDL_Window *window);
#if SB_GAMEPAD
int gamepad_connected(void);
#else
static inline int gamepad_connected(void) {
  return 0;
}
#endif
void gamepad_quit(void);

#endif

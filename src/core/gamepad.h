#ifndef SB_GAMEPAD_H
#define SB_GAMEPAD_H

#include <SDL2/SDL.h>

void gamepad_init(void);
void gamepad_device_changed(void);
void gamepad_update(SDL_Window *window);
#if SB_GAMEPAD
int gamepad_connected(void);
int gamepad_ok(void); /* the OK being handled is a controller's A */
void gamepad_button(const SDL_ControllerButtonEvent *e); /* SDL_CONTROLLERBUTTONDOWN */
#else
static inline int gamepad_connected(void) {
  return 0;
}
static inline int gamepad_ok(void) {
  return 0;
}
#endif
void gamepad_quit(void);

#endif

#ifndef SB_GAMEPAD_H
#define SB_GAMEPAD_H

#include <SDL2/SDL.h>

void gamepad_init(void);
void gamepad_device_changed(void);
void gamepad_update(SDL_Window *window);
int gamepad_connected(void);
void gamepad_quit(void);

#endif

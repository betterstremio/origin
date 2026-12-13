#if SB_GAMEPAD
#include "core/gamepad.h"
#include "core/app.h"
#include "core/keys.h"
#include "screens/player.h"
#include <stdio.h>

/* The buttons (by their place in the table below) a platform already turns into keys by itself and which would then
   arrive twice: tvOS does it for a game controller as it does for the Siri Remote (D-pad, A, B, Start). */
#ifdef SB_GAMEPAD_SYSTEM_KEYS
#define SYSTEM_MASK 0x7fu
#else
#define SYSTEM_MASK 0u
#endif

static SDL_GameController *pad;
static unsigned held, blocked;
static Uint32 repeatAt[4];
static int focused, rescan = 1;

static const struct {
  int key;
  SDL_GameControllerButton button;
} buttons[] = {
  { K_LEFT, SDL_CONTROLLER_BUTTON_DPAD_LEFT },
  { K_RIGHT, SDL_CONTROLLER_BUTTON_DPAD_RIGHT },
  { K_UP, SDL_CONTROLLER_BUTTON_DPAD_UP },
  { K_DOWN, SDL_CONTROLLER_BUTTON_DPAD_DOWN },
  { K_OK, SDL_CONTROLLER_BUTTON_A },
  { K_BACK, SDL_CONTROLLER_BUTTON_B },
  { K_PLAYPAUSE, SDL_CONTROLLER_BUTTON_START },
  { K_REW, SDL_CONTROLLER_BUTTON_LEFTSHOULDER },
  { K_FF, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER },
};

void gamepad_init(void) {
#ifdef SDL_HINT_TV_REMOTE_AS_JOYSTICK
  /* the Apple TV's Siri Remote is not a game controller here: opened as one, SDL stops sending its presses as keys */
  SDL_SetHint(SDL_HINT_TV_REMOTE_AS_JOYSTICK, "0");
#endif
  if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) < 0)
    fprintf(stderr, "[gamepad] %s\n", SDL_GetError());
}

void gamepad_device_changed(void) {
  rescan = 1;
}

static void dispatch(unsigned pressed) {
  Uint32 now = SDL_GetTicks();
  for (unsigned i = 0; i < sizeof buttons / sizeof *buttons; i++) {
    unsigned bit = 1u << i;
    if ((pressed ^ held) & bit) {
      app_key(buttons[i].key, !!(pressed & bit), 0);
      if (i < 4)
        repeatAt[i] = now + 350;
    } else if (i < 4 && (pressed & bit) && SDL_TICKS_PASSED(now, repeatAt[i])) {
      app_key(buttons[i].key, 1, 1);
      repeatAt[i] = now + 100;
    }
  }
  held = pressed;
}

void gamepad_update(SDL_Window *window) {
  if (!SDL_WasInit(SDL_INIT_GAMECONTROLLER))
    return;
  if (pad && !SDL_GameControllerGetAttached(pad)) {
    player_key_cancel();
    dispatch(0);
    SDL_GameControllerClose(pad);
    pad = NULL;
    rescan = 1;
  }
  if (!pad && rescan) {
    rescan = 0;
    for (int i = 0, count = SDL_NumJoysticks(); i < count && !pad; i++)
      if (SDL_IsGameController(i))
        pad = SDL_GameControllerOpen(i);
  }
  if (!pad)
    return;

  unsigned pressed = 0;
  for (unsigned i = 0; i < sizeof buttons / sizeof *buttons; i++)
    if (SDL_GameControllerGetButton(pad, buttons[i].button))
      pressed |= 1u << i;

  /* A smaller release threshold keeps an almost centred stick from sending repeated taps. */
  static unsigned stick;
  int x = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX);
  int y = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY);
  int axes[] = { -x, x, -y, y };
  unsigned direction = 0;
  int strength = 0;
  for (unsigned i = 0; i < 4; i++)
    if (axes[i] > strength && axes[i] > (stick == (1u << i) ? 11000 : 16000)) {
      strength = axes[i];
      direction = 1u << i;
    }
  stick = direction;
  unsigned dpad = pressed & 15u;
  pressed &= ~SYSTEM_MASK;
  if (!dpad)
    pressed |= stick; /* the D-pad takes precedence when both are pressed */

  int active = (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) && !app_away();
  if (!active || !focused)
    blocked = pressed; /* a button held while another window had focus must be released first */
  focused = active;
  blocked &= pressed;
  dispatch(active ? pressed & ~blocked : 0);
}

int gamepad_connected(void) {
  return pad != NULL;
}

void gamepad_quit(void) {
  if (pad)
    SDL_GameControllerClose(pad);
  pad = NULL;
}

#endif

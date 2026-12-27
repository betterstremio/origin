#if SB_GAMEPAD
#include "core/gamepad.h"
#include "core/app.h"
#include "core/form.h"
#include "core/keys.h"
#include "screens/player.h"
#include <stdio.h>

/* The buttons (by their place in the table below) a platform already turns into keys by itself and which would then
   arrive twice: tvOS does it for a game controller as it does for the Siri Remote (D-pad, A, B, Start, and X, which it
   sends as Play/Pause). */
#ifdef SB_GAMEPAD_SYSTEM_KEYS
#define SYSTEM_MASK (0x7fu | 1u << 9)
#else
#define SYSTEM_MASK 0u
#endif

#define MAXPADS 4
static SDL_GameController *pads[MAXPADS]; /* every one connected: whichever is in the viewer's hands works */
static unsigned held, blocked, tapped;
static int okNow;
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
  { K_MENU, SDL_CONTROLLER_BUTTON_X }, /* (its place is in SYSTEM_MASK too) */
  { K_GREEN, SDL_CONTROLLER_BUTTON_Y },
  { K_RED, SDL_CONTROLLER_BUTTON_BACK },
  { K_CH_DOWN, SDL_CONTROLLER_BUTTON_INVALID }, /* the triggers: axes, read apart */
  { K_CH_UP, SDL_CONTROLLER_BUTTON_INVALID },
};
#define NBUTTONS (sizeof buttons / sizeof *buttons)
static Uint32 repeatAt[NBUTTONS];
#define TRIGGER_L (1u << 12)
#define TRIGGER_R (1u << 13)
static int sent[NBUTTONS]; /* the key each one held was sent as: its release is that key's */

/* the buttons a remote has no arrows, OK or Back for, by what is on screen (K_NONE: nothing).
   X: what holding OK opens, a letter less where text is typed, Subtitles in the player.
   Y: Search; Audio in the player. View (Select, Create): Settings. The triggers: the channel before or after; not the
   episode, as one is pressed by putting the controller down */
static int key_of(int key) {
  if (key != K_MENU && key != K_GREEN && key != K_RED && key != K_CH_UP && key != K_CH_DOWN)
    return key;
  if (form_touch())
    return K_NONE; /* a phone's pages have no focus for these */
  if (player_open()) {
    PlayerNow now;
    if (key == K_CH_UP || key == K_CH_DOWN)
      return player_now(&now) && now.channel ? key : K_NONE;
    return key == K_GREEN ? K_BLUE : key == K_RED ? K_NONE : key;
  }
  return key == K_MENU && app_typing() ? K_ERASE : key;
}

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
  for (unsigned i = 0; i < NBUTTONS; i++) {
    unsigned bit = 1u << i;
    int down = !!(pressed & bit);
    if ((pressed ^ held) & bit) {
      if (down)
        sent[i] = key_of(buttons[i].key);
      okNow = sent[i] == K_OK;
      if (sent[i] != K_NONE)
        app_key(sent[i], down, 0);
      okNow = 0;
      repeatAt[i] = now + 350;
    } else if (down && (i < 4 || sent[i] == K_REW || sent[i] == K_FF) && SDL_TICKS_PASSED(now, repeatAt[i])) {
      app_key(sent[i], 1, 1);
      repeatAt[i] = now + 100;
    }
  }
  held = pressed;
}

/* a controller that went, or the window that did: nothing the held buttons stood for happens (a card held with A would
   open as if A had been let go) */
static void let_go(void) {
  if (!held)
    return;
  player_key_cancel();
  app_ok_forget();
  dispatch(0);
}

int gamepad_connected(void) {
  for (int p = 0; p < MAXPADS; p++)
    if (pads[p])
      return 1;
  return 0;
}

static void pad_add(SDL_GameController *c) {
  int place = -1;
  for (int p = 0; c && p < MAXPADS; p++) {
    if (pads[p] == c) {
      place = -1;
      break;
    } /* open already: SDL counts how often */
    if (!pads[p] && place < 0)
      place = p;
  }
  if (place >= 0)
    pads[place] = c;
  else if (c)
    SDL_GameControllerClose(c);
}

static unsigned read_buttons(SDL_GameController *pad) {
  unsigned pressed = 0;
  for (unsigned i = 0; i < NBUTTONS; i++)
    if (buttons[i].button != SDL_CONTROLLER_BUTTON_INVALID && SDL_GameControllerGetButton(pad, buttons[i].button))
      pressed |= 1u << i;
  if (SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > (held & TRIGGER_L ? 11000 : 16000))
    pressed |= TRIGGER_L;
  if (SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > (held & TRIGGER_R ? 11000 : 16000))
    pressed |= TRIGGER_R;
  return pressed;
}

/* The direction the left stick is pushed in. A smaller release threshold keeps an almost centred stick from sending
   repeated taps (was: what it gave the frame before). */
static unsigned read_stick(SDL_GameController *pad, unsigned was) {
  int x = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX);
  int y = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY);
  int axes[] = { -x, x, -y, y };
  unsigned direction = 0;
  int strength = 0;
  for (unsigned i = 0; i < 4; i++)
    if (axes[i] > strength && axes[i] > (was == (1u << i) ? 11000 : 16000)) {
      strength = axes[i];
      direction = 1u << i;
    }
  return direction;
}

void gamepad_update(SDL_Window *window) {
  static unsigned sticks[MAXPADS];
  if (!SDL_WasInit(SDL_INIT_GAMECONTROLLER))
    return;
  for (int p = 0; p < MAXPADS; p++)
    if (pads[p] && !SDL_GameControllerGetAttached(pads[p])) {
      let_go();
      SDL_GameControllerClose(pads[p]);
      pads[p] = NULL;
      sticks[p] = 0;
      focused = 0; /* (what another one holds now is not a new press) */
      rescan = 1;
    }
  if (rescan) {
    rescan = 0;
    for (int i = 0, count = SDL_NumJoysticks(); i < count; i++)
      if (SDL_IsGameController(i))
        pad_add(SDL_GameControllerOpen(i));
  }
  if (!gamepad_connected()) {
    tapped = 0;
    return;
  }

  unsigned pressed = tapped, direction = 0;
  tapped = 0;
  for (int p = 0; p < MAXPADS; p++)
    if (pads[p]) {
      pressed |= read_buttons(pads[p]);
      direction |= sticks[p] = read_stick(pads[p], sticks[p]);
    }
  unsigned dpad = pressed & 15u;
  pressed &= ~SYSTEM_MASK;
  if (!dpad)
    pressed |= direction; /* the D-pad takes precedence when both are pressed */

  int active = (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) && !app_away();
  if (!active || !focused)
    blocked = pressed; /* a button held while another window had focus must be released first */
  if (!active && focused)
    let_go();
  focused = active;
  blocked &= pressed;
  dispatch(active ? pressed & ~blocked : 0);
}

/* a button pressed and let go between two frames is a press too: the state read once a frame has nothing of it */
void gamepad_button(const SDL_ControllerButtonEvent *e) {
  for (unsigned i = 0; i < NBUTTONS; i++)
    if (buttons[i].button != SDL_CONTROLLER_BUTTON_INVALID && e->button == buttons[i].button)
      tapped |= 1u << i;
}

int gamepad_ok(void) {
  return okNow;
}

void gamepad_quit(void) {
  for (int p = 0; p < MAXPADS; p++) {
    if (pads[p])
      SDL_GameControllerClose(pads[p]);
    pads[p] = NULL;
  }
}

#endif

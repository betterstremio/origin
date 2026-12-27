/* core/gamepad.c over a controller made here: its SDL calls are this file's */
#define SB_GAMEPAD 1
#include "../../src/core/gamepad.c"
#include <string.h>

static int fails, checks;
#define CHECK(c, what)                               \
  do {                                               \
    checks++;                                        \
    if (!(c)) {                                      \
      fails++;                                       \
      printf("FAIL %s (got \"%s\")\n", what, heard); \
    }                                                \
  } while (0)

static int down[SDL_CONTROLLER_BUTTON_MAX], axis[SDL_CONTROLLER_AXIS_MAX], phone, film, channel, typing, away;
static int down2[SDL_CONTROLLER_BUTTON_MAX], npads = 1, gone, unfocused, opens[2], forgot, okSaid;
static Uint32 now;
static char heard[256]; /* "+key" pressed, "-key" released, "*key" repeated */

void app_ok_forget(void) {
  forgot++;
}
void app_key(int k, int d, int repeat) {
  okSaid = gamepad_ok();
  size_t n = strlen(heard);
  snprintf(heard + n, sizeof heard - n, "%s%d ", repeat ? "*" : d ? "+" : "-", k);
}
int app_away(void) {
  return away;
}
int app_typing(void) {
  return typing;
}
int form_touch(void) {
  return phone;
}
int player_open(void) {
  return film || channel;
}
int player_now(PlayerNow *o) {
  memset(o, 0, sizeof *o);
  o->channel = channel;
  return film || channel;
}
void player_key_cancel(void) {}
int SDL_InitSubSystem(Uint32 f) {
  (void)f;
  return 0;
}
Uint32 SDL_WasInit(Uint32 f) {
  return f;
}
const char *SDL_GetError(void) {
  return "";
}
SDL_bool SDL_SetHint(const char *a, const char *b) {
  (void)a, (void)b;
  return SDL_TRUE;
}
Uint32 SDL_GetTicks(void) {
  return now;
}
Uint32 SDL_GetWindowFlags(SDL_Window *w) {
  (void)w;
  return unfocused ? 0 : SDL_WINDOW_INPUT_FOCUS;
}
int SDL_NumJoysticks(void) {
  return npads;
}
SDL_bool SDL_IsGameController(int i) {
  (void)i;
  return SDL_TRUE;
}
SDL_GameController *SDL_GameControllerOpen(int i) {
  if (gone) /* (the second one is alone) */
    i = 1;
  opens[i]++;
  return (SDL_GameController *)(i ? down2 : down);
}
void SDL_GameControllerClose(SDL_GameController *c) {
  opens[(int *)c == down2]--;
}
SDL_bool SDL_GameControllerGetAttached(SDL_GameController *c) {
  return gone && (int *)c == down ? SDL_FALSE : SDL_TRUE;
}
Uint8 SDL_GameControllerGetButton(SDL_GameController *c, SDL_GameControllerButton b) {
  return b >= 0 ? (Uint8)((int *)c)[b] : 0;
}
Sint16 SDL_GameControllerGetAxis(SDL_GameController *c, SDL_GameControllerAxis a) {
  return (int *)c == down ? (Sint16)axis[a] : 0;
}

static void frame(void) {
  now += 16;
  gamepad_update(NULL);
}
static int tap(int *what, int value, int key) { /* pressed for two frames: that key alone, once (K_NONE: silence) */
  char want[32] = "";
  heard[0] = 0;
  *what = value;
  frame();
  frame();
  *what = 0;
  frame();
  if (key != K_NONE)
    snprintf(want, sizeof want, "+%d -%d ", key, key);
  return !strcmp(heard, want);
}
#define B(b) &down[SDL_CONTROLLER_BUTTON_##b], 1
#define LT &axis[SDL_CONTROLLER_AXIS_TRIGGERLEFT], 32767
#define RT &axis[SDL_CONTROLLER_AXIS_TRIGGERRIGHT], 32767

int main(void) {
  gamepad_init();
  frame();
  CHECK(tap(B(A), K_OK) && tap(B(B), K_BACK) && tap(B(START), K_PLAYPAUSE), "A, B and Start as before");
  CHECK(tap(B(LEFTSHOULDER), K_REW) && tap(B(RIGHTSHOULDER), K_FF), "the shoulders seek");
  CHECK(tap(B(X), K_MENU), "X: the menu");
  CHECK(tap(B(Y), K_GREEN), "Y: Search");
  CHECK(tap(B(BACK), K_RED), "View: Settings");
  CHECK(tap(LT, K_CH_DOWN) && tap(RT, K_CH_UP), "the triggers step the channels");
  CHECK(tap(&axis[SDL_CONTROLLER_AXIS_TRIGGERRIGHT], 9000, K_NONE), "a trigger only touched");
  typing = 1;
  CHECK(tap(B(X), K_ERASE), "X where text is typed: a letter less");
  typing = 0;
  film = 1;
  CHECK(tap(B(X), K_MENU) && tap(B(Y), K_BLUE), "in a film: Subtitles and Audio");
  CHECK(tap(B(BACK), K_NONE) && tap(LT, K_NONE) && tap(RT, K_NONE), "in a film: nothing by accident");
  film = 0;
  channel = 1;
  CHECK(tap(LT, K_CH_DOWN) && tap(RT, K_CH_UP), "a channel: the one before, the next");
  channel = 0;
  phone = 1;
  CHECK(tap(B(X), K_NONE) && tap(B(Y), K_NONE) && tap(B(BACK), K_NONE) && tap(B(A), K_OK), "a phone: as before");
  phone = 0;

  /* pressed on a page, let go in the player: the release is of the key that was pressed */
  heard[0] = 0;
  down[SDL_CONTROLLER_BUTTON_Y] = 1;
  frame();
  film = 1;
  down[SDL_CONTROLLER_BUTTON_Y] = 0;
  frame();
  film = 0;
  char want[32];
  snprintf(want, sizeof want, "+%d -%d ", K_GREEN, K_GREEN);
  CHECK(!strcmp(heard, want), "the release is that key's");

  /* only the arrows repeat */
  heard[0] = 0;
  down[SDL_CONTROLLER_BUTTON_DPAD_DOWN] = 1;
  for (int i = 0; i < 40; i++)
    frame();
  down[SDL_CONTROLLER_BUTTON_DPAD_DOWN] = 0;
  frame();
  int n = 0;
  for (const char *c = heard; *c; c++)
    n += *c == '*';
  CHECK(n == 3, "a held arrow repeats");
  heard[0] = 0;
  down[SDL_CONTROLLER_BUTTON_RIGHTSHOULDER] = 1;
  for (int i = 0; i < 40; i++)
    frame();
  down[SDL_CONTROLLER_BUTTON_RIGHTSHOULDER] = 0;
  frame();
  CHECK(strchr(heard, '*') != NULL, "a held shoulder goes on seeking");
  heard[0] = 0;
  axis[SDL_CONTROLLER_AXIS_TRIGGERRIGHT] = 32767;
  for (int i = 0; i < 40; i++)
    frame();
  CHECK(!strchr(heard, '*'), "a held trigger does not");
  axis[SDL_CONTROLLER_AXIS_TRIGGERRIGHT] = 0;
  frame();

  /* held while the app was away: nothing until it is let go */
  away = 1;
  down[SDL_CONTROLLER_BUTTON_X] = 1;
  frame();
  away = 0;
  heard[0] = 0;
  frame();
  CHECK(!heard[0], "held from before: not a press");
  down[SDL_CONTROLLER_BUTTON_X] = 0;
  frame();
  CHECK(tap(B(X), K_MENU), "and then it is one again");

  /* pressed and let go within a frame */
  SDL_ControllerButtonEvent e = { .type = SDL_CONTROLLERBUTTONDOWN, .button = SDL_CONTROLLER_BUTTON_A };
  heard[0] = 0;
  gamepad_button(&e);
  frame();
  frame();
  snprintf(want, sizeof want, "+%d -%d ", K_OK, K_OK);
  CHECK(!strcmp(heard, want), "a very short press counts, once");
  CHECK(!gamepad_ok(), "a controller's A only while it is handed on");
  down[SDL_CONTROLLER_BUTTON_A] = 1;
  frame();
  CHECK(okSaid, "A is said to be a controller's");

  /* the window loses the focus with A held: the card does not open */
  forgot = 0;
  unfocused = 1;
  frame();
  CHECK(forgot == 1, "focus lost: the held card is forgotten");
  unfocused = 0;
  heard[0] = 0;
  frame();
  CHECK(!heard[0], "and is not pressed again on return");
  down[SDL_CONTROLLER_BUTTON_A] = 0;
  frame();

  /* a second controller: both work; the first one goes with A held */
  npads = 2;
  gamepad_device_changed();
  frame();
  CHECK(opens[0] == 1 && opens[1] == 1, "each is open once");
  CHECK(tap(&down2[SDL_CONTROLLER_BUTTON_DPAD_RIGHT], 1, K_RIGHT) && tap(B(DPAD_LEFT), K_LEFT), "both work");
  down[SDL_CONTROLLER_BUTTON_A] = 1;
  frame();
  forgot = 0;
  gone = 1;
  npads = 1;
  frame();
  frame();
  CHECK(forgot == 1 && opens[0] == 0 && opens[1] == 1, "one gone: closed, and its held card forgotten");
  down[SDL_CONTROLLER_BUTTON_A] = 0;
  CHECK(tap(&down2[SDL_CONTROLLER_BUTTON_B], 1, K_BACK), "the other one goes on");
  gamepad_quit();
  CHECK(!gamepad_connected() && opens[1] == 0, "all closed at the end");
  printf("gamepad: %d checks, %d failed\n", checks, fails);
  return fails != 0;
}

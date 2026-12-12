/* tvOS: the Siri Remote's touch surface. SDL's view reads a swipe two ways at once: as arrow keys (four swipe
   recognizers, one key at the end of a swipe) and as touches (SDL_FINGER* events). The app steps the focus from the
   touches itself (core/swipe.c, main.c), so the recognizers go, or each swipe would move twice. Called on the main
   thread after the window exists. */
#import <UIKit/UIKit.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_syswm.h>
#include "platform/tvos/remote.h"
#include "platform/plat.h"
#include "core/swipe.h"
#include "core/app.h"
#include "core/keys.h"
#include "screens/player.h"

static void drop_swipes(UIView *v) {
  for (UIGestureRecognizer *g in [v.gestureRecognizers copy])
    if ([g isKindOfClass:UISwipeGestureRecognizer.class])
      [v removeGestureRecognizer:g];
  for (UIView *s in v.subviews)
    drop_swipes(s);
}

void tvos_remote_prepare(SDL_Window *w) {
  SDL_SysWMinfo i;
  SDL_VERSION(&i.version);
  if (!w || !SDL_GetWindowWMInfo(w, &i) || i.subsystem != SDL_SYSWM_UIKIT)
    return;
  UIWindow *win = i.info.uikit.window;
  if (win.rootViewController.view)
    drop_swipes(win.rootViewController.view);
  drop_swipes(win);
}

static Swipe pad; /* the Siri Remote's touch surface */
static SDL_FingerID padFinger;

void remote_pad_reset(void) {
  swipe_reset(&pad);
}
int remote_pad_event(const SDL_Event *e) {
  if (e->type == SDL_KEYDOWN) {
    int k = plat_map_key(&e->key);
    if ((k >= K_LEFT && k <= K_DOWN) || k == K_OK)
      swipe_cancel(&pad); /* a click on the surface (its edge is an arrow, its middle Select): not a swipe too */
    return 0;
  }
  if (e->type == SDL_FINGERDOWN) {
    padFinger = e->tfinger.fingerId;
    swipe_down(&pad, e->tfinger.x, e->tfinger.y, e->tfinger.timestamp);
    return 1;
  }
  if (e->type == SDL_FINGERMOTION || e->type == SDL_FINGERUP) {
    if (e->tfinger.fingerId == padFinger) { /* (one finger: a second is not a swipe) */
      if (e->type == SDL_FINGERMOTION)
        swipe_move(&pad, e->tfinger.x, e->tfinger.y, e->tfinger.timestamp);
      else
        swipe_up(&pad, e->tfinger.x, e->tfinger.y, e->tfinger.timestamp);
    }
    return 1;
  }
  /* (the surface is no mouse: a touch that SDL made a click of would press what the finger's place maps to) */
  return (e->type == SDL_MOUSEMOTION && e->motion.which == SDL_TOUCH_MOUSEID) ||
         ((e->type == SDL_MOUSEBUTTONDOWN || e->type == SDL_MOUSEBUTTONUP) && e->button.which == SDL_TOUCH_MOUSEID);
}
void remote_pad_tick(void) {
  int dx, dy;
  if (!swipe_take(&pad, SDL_GetTicks(), &dx, &dy)) /* (one step a frame, spaced by the swipe) */
    return;
  if (player_open())
    swipe_cancel(&pad); /* the player: one press per swipe (seek_by speeds up presses that come fast) */
  int k = dx < 0 ? K_LEFT : dx > 0 ? K_RIGHT : dy < 0 ? K_UP : K_DOWN;
  app_key(k, 1, 0); /* a step of the focus, as the arrow's own press and release */
  app_key(k, 0, 0);
}

/* tvOS: the Siri Remote's touch surface. SDL's view reads a swipe two ways at once: as arrow keys (four swipe
   recognizers, one key at the end of a swipe) and as touches (SDL_FINGER* events). The app steps the focus from the
   touches itself (core/swipe.c, main.c), so the recognizers go, or each swipe would move twice. Called on the main
   thread after the window exists. */
#import <UIKit/UIKit.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_syswm.h>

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

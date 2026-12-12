/* tvOS: whether the system's keyboard is up. SDL_StartTextInput makes SDL's hidden UITextField the first responder, and
   tvOS shows its keyboard for it (an iPhone nearby offers to type on it). SDL does not hear the keyboard go on tvOS (its
   keyboard notifications are for iOS only), so "text input active" stays on after Done or Menu; the field giving up its
   first-responder place is what says so. Called from the thread that runs the frame loop, the main one. */
#import <UIKit/UIKit.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_syswm.h>

static UITextField *find_field(UIView *v) {
  if ([v isKindOfClass:UITextField.class])
    return (UITextField *)v;
  for (UIView *s in v.subviews) {
    UITextField *f = find_field(s);
    if (f)
      return f;
  }
  return nil;
}

int plat_keyboard_shown(void) {
  if (![NSThread isMainThread])
    return -1;
  SDL_Window *w = SDL_GetKeyboardFocus();
  SDL_SysWMinfo i;
  SDL_VERSION(&i.version);
  if (!w || !SDL_GetWindowWMInfo(w, &i) || i.subsystem != SDL_SYSWM_UIKIT)
    return -1;
  UITextField *f = find_field(i.info.uikit.window.rootViewController.view);
  return f ? (f.isFirstResponder ? 1 : 0) : -1;
}

/* iOS and tvOS: the system keyboard's field (plat.h, plat_keyboard_field). SDL types every field of the app through one
   hidden UITextField of its own, which it fills with 64 spaces (so that a Backspace always has something to take) and
   never empties: what changes there is compared with what SDL saw last (committedText, SDL_uikitviewcontroller.m) and
   sent as text and Backspaces. Left alone, the field kept what the last field typed: tvOS's keyboard, which shows that
   field's text, opened for Search with the e-mail of the sign-in in it, and not the query being edited; its Backspace
   took characters from the query the viewer could not see there. Here the field gets the spaces and the text of the
   field that opens it, SDL's record of it the same, and the keys that field needs. Called on the main thread (the frame
   loop's). */
#include <TargetConditionals.h>
#if TARGET_OS_IPHONE
#import <UIKit/UIKit.h>
#import <objc/runtime.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_syswm.h>
#include "platform/plat.h"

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
static UITextField *sdl_field(void) {
  SDL_Window *w = SDL_GetKeyboardFocus();
  if (!w)
    w = SDL_GL_GetCurrentWindow();
  SDL_SysWMinfo i;
  SDL_VERSION(&i.version);
  if (!w || !SDL_GetWindowWMInfo(w, &i) || i.subsystem != SDL_SYSWM_UIKIT)
    return nil;
  return find_field(i.info.uikit.window.rootViewController.view);
}

void plat_keyboard_field(const char *text, int kind) {
  if (![NSThread isMainThread])
    return;
  UITextField *f = sdl_field();
  if (!f)
    return;
  /* the text: only where SDL's record of it can be set too (else the next change would be read against the old one) */
  id vc = f.delegate;
  Ivar committed = vc ? class_getInstanceVariable([vc class], "committedText") : NULL;
  Ivar obligate = vc ? class_getInstanceVariable([vc class], "obligateForBackspace") : NULL;
  if (committed && !f.markedTextRange) {
    id pad = obligate ? object_getIvar(vc, obligate) : nil;
    if (![pad isKindOfClass:NSString.class] || [pad length] < 16)
      pad = [@"" stringByPaddingToLength:64 withString:@" " startingAtIndex:0];
    NSString *t = kind == KB_SECRET || !text ? @"" : [NSString stringWithUTF8String:text];
    NSString *all = [pad stringByAppendingString:t ?: @""];
    f.text = all; /* (a change made here is not one the keyboard made: UIKit does not post it, so SDL sends nothing) */
    object_setIvar(vc, committed, all);
  }
  f.keyboardType = kind == KB_EMAIL ? UIKeyboardTypeEmailAddress : UIKeyboardTypeDefault;
  f.returnKeyType = kind == KB_SEARCH  ? UIReturnKeySearch
                    : kind == KB_EMAIL ? UIReturnKeyNext
                    : kind == KB_NAME  ? UIReturnKeyDone
                                       : UIReturnKeyDefault;
  f.autocapitalizationType = kind == KB_NAME ? UITextAutocapitalizationTypeWords : UITextAutocapitalizationTypeNone;
  f.autocorrectionType = UITextAutocorrectionTypeNo; /* (as SDL has it: a word put right would come as Backspaces) */
  f.spellCheckingType = UITextSpellCheckingTypeNo;
  f.smartQuotesType = UITextSmartQuotesTypeNo;
  f.smartDashesType = UITextSmartDashesTypeNo;
  f.smartInsertDeleteType = UITextSmartInsertDeleteTypeNo;
  /* the e-mail of an account: the iPhone that types for an Apple TV, or the phone itself, offers the saved ones */
  f.textContentType = kind == KB_EMAIL ? UITextContentTypeUsername : nil;
  if (f.isFirstResponder)
    [f reloadInputViews]; /* (already up, for another field: it takes the new keys) */
}
#endif

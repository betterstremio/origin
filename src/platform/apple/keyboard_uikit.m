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
#include <stdio.h>
#include <string.h>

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
static UIViewController *sdl_root(void) {
  SDL_Window *w = SDL_GetKeyboardFocus();
  if (!w)
    w = SDL_GL_GetCurrentWindow();
  SDL_SysWMinfo i;
  SDL_VERSION(&i.version);
  if (!w || !SDL_GetWindowWMInfo(w, &i) || i.subsystem != SDL_SYSWM_UIKIT)
    return nil;
  return i.info.uikit.window.rootViewController;
}
static UITextField *sdl_field(void) {
  UIViewController *vc = sdl_root();
  return vc ? find_field(vc.view) : nil;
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

/* ---- a password, typed into the system's own secure field (plat.h, plat_secret_ask). SDL's field cannot be made
   secure: a secure field empties itself at the first key of a new edit, and SDL would read that as 64 Backspaces and
   then lose track of its spaces. So the password gets a system dialog of its own: its field is secure (dots, no
   learning, no third-party keyboard, the system's password AutoFill), its keyboard opens at once (tvOS: the full-screen
   one, which an iPhone can type on), and Done or Cancel closes it. The answer waits for plat_secret_poll. ---- */
static int secretState; /* 0 nothing asked, 2 waiting, 1 typed, -1 cancelled */
static char secretText[256];
/* iOS: SDL starts its own text input when a keyboard shows that it did not ask for, which would take the keyboard from
   the dialog's field; it does not hear of the keyboards while the dialog is up */
static void sdl_keyboard_watch(UIViewController *vc, int on) {
#if !TARGET_OS_TV
  NSNotificationCenter *c = NSNotificationCenter.defaultCenter;
  NSString *const names[4] = { UIKeyboardWillShowNotification, UIKeyboardDidShowNotification,
                               UIKeyboardWillHideNotification, UIKeyboardDidHideNotification };
  SEL const sels[4] = { @selector(keyboardWillShow:), @selector(keyboardDidShow:), @selector(keyboardWillHide:),
                        @selector(keyboardDidHide:) };
  for (int i = 0; i < 4; i++) {
    if (![vc respondsToSelector:sels[i]])
      continue;
    if (on)
      [c addObserver:vc selector:sels[i] name:names[i] object:nil];
    else
      [c removeObserver:vc name:names[i] object:nil];
  }
#else
  (void)vc;
  (void)on;
#endif
}
static void secret_end(UIViewController *root, int state, NSString *text) {
  const char *t = state > 0 && text ? text.UTF8String : "";
  snprintf(secretText, sizeof secretText, "%s", t ? t : "");
  secretState = state;
  sdl_keyboard_watch(root, 1);
}
int plat_secret_ask(const char *title, const char *current, const char *done, const char *cancel) {
  if (![NSThread isMainThread] || secretState == 2)
    return 0;
  UIViewController *root = sdl_root(), *vc = root;
  while (vc.presentedViewController)
    vc = vc.presentedViewController;
  if (!vc)
    return 0;
  if (SDL_IsTextInputActive())
    SDL_StopTextInput(); /* (SDL's field gives the keyboard up first) */
  NSString *(^ns)(const char *) = ^NSString *(const char *c) {
    return c ? [NSString stringWithUTF8String:c] ?: @"" : @"";
  };
  UIAlertController *a = [UIAlertController alertControllerWithTitle:ns(title)
                                                              message:nil
                                                       preferredStyle:UIAlertControllerStyleAlert];
  [a addTextFieldWithConfigurationHandler:^(UITextField *f) {
    f.secureTextEntry = YES;
    f.textContentType = UITextContentTypePassword;
    f.autocapitalizationType = UITextAutocapitalizationTypeNone;
    f.autocorrectionType = UITextAutocorrectionTypeNo;
    f.returnKeyType = UIReturnKeyDone;
    f.text = ns(current);
  }];
  __weak UIAlertController *wa = a;
  UIAlertAction *ok = [UIAlertAction actionWithTitle:ns(done)
                                               style:UIAlertActionStyleDefault
                                             handler:^(UIAlertAction *x) {
                                               (void)x;
                                               secret_end(root, 1, wa.textFields.firstObject.text);
                                             }];
  [a addAction:[UIAlertAction actionWithTitle:ns(cancel)
                                        style:UIAlertActionStyleCancel
                                      handler:^(UIAlertAction *x) {
                                        (void)x;
                                        secret_end(root, -1, nil);
                                      }]];
  [a addAction:ok];
  a.preferredAction = ok;
  secretState = 2;
  secretText[0] = 0;
  sdl_keyboard_watch(root, 0);
  [vc presentViewController:a
                   animated:YES
                 completion:^{
                   [wa.textFields.firstObject becomeFirstResponder];
                 }];
  return 1;
}
int plat_secret_poll(char *out, size_t cap) {
  int s = secretState;
  if (s == 2 || s == 0)
    return s == 2 ? 2 : 0;
  secretState = 0;
  if (s > 0 && out && cap)
    snprintf(out, cap, "%s", secretText);
  memset(secretText, 0, sizeof secretText);
  return s;
}
#endif

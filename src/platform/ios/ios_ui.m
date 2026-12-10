/* iOS: what only UIKit and AVFoundation can do, for plat_ios.c. Every call may come from any thread; UIKit gets them on
   the main one. */
#import <UIKit/UIKit.h>
#import <AVFoundation/AVFoundation.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_syswm.h>
#include <stdatomic.h>

static atomic_int bright = -1; /* the screen's brightness 0-100, kept for the thread that asks */

static UIWindow *ui_window(SDL_Window *w) {
  SDL_SysWMinfo i;
  SDL_VERSION(&i.version);
  return w && SDL_GetWindowWMInfo(w, &i) && i.subsystem == SDL_SYSWM_UIKIT ? i.info.uikit.window : nil;
}
static void on_main(void (^b)(void)) {
  if ([NSThread isMainThread])
    b();
  else
    dispatch_async(dispatch_get_main_queue(), b);
}

/* the screen's turn: 0 as the device browses (a phone upright, a tablet either way), 1 sideways for a film. SDL reads
   its hint when UIKit asks which turns are allowed; the system is asked to ask again */
void ios_ui_orientation(int landscape) {
  BOOL pad = UIDevice.currentDevice.userInterfaceIdiom == UIUserInterfaceIdiomPad;
  SDL_SetHint(SDL_HINT_ORIENTATIONS, landscape ? "LandscapeLeft LandscapeRight"
                                      : pad     ? "Portrait PortraitUpsideDown LandscapeLeft LandscapeRight"
                                                : "Portrait");
  on_main(^{
    UIInterfaceOrientationMask m = landscape ? UIInterfaceOrientationMaskLandscape
                                   : pad     ? UIInterfaceOrientationMaskAll
                                             : UIInterfaceOrientationMaskPortrait;
    for (UIScene *s in UIApplication.sharedApplication.connectedScenes) {
      if (![s isKindOfClass:UIWindowScene.class])
        continue;
      UIWindowScene *ws = (UIWindowScene *)s;
      if (@available(iOS 16.0, *)) {
        [ws.windows.firstObject.rootViewController setNeedsUpdateOfSupportedInterfaceOrientations];
        [ws requestGeometryUpdateWithPreferences:[[UIWindowSceneGeometryPreferencesIOS alloc]
                                                     initWithInterfaceOrientations:m]
                                    errorHandler:^(NSError *e) {
                                      (void)e;
                                    }];
      } else { /* (iOS 15: the device is told which way to turn) */
        [UIDevice.currentDevice setValue:@(landscape ? UIInterfaceOrientationLandscapeRight
                                                      : UIInterfaceOrientationPortrait)
                                  forKey:@"orientation"];
        [UIViewController attemptRotationToDeviceOrientation];
      }
    }
  });
}
void ios_ui_immersive(SDL_Window *w, int on) {
  SDL_SetHint(SDL_HINT_IOS_HIDE_HOME_INDICATOR, on ? "1" : "0"); /* 1: dimmed until touched, 0: shown */
  UIWindow *uw = ui_window(w);
  on_main(^{
    [uw.rootViewController setNeedsUpdateOfHomeIndicatorAutoHidden];
  });
}
void ios_ui_haptic(void) {
  on_main(^{
    UIImpactFeedbackGenerator *g = [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleMedium];
    [g impactOccurred];
  });
}
/* the status bar, notch and home indicator's room, in points (the caller turns them into pixels) */
void ios_ui_safe_area(SDL_Window *w, float *top, float *bottom, float *left, float *right) {
  UIWindow *uw = ui_window(w);
  UIEdgeInsets i = uw ? uw.safeAreaInsets : UIEdgeInsetsZero;
  *top = (float)i.top;
  *bottom = (float)i.bottom;
  *left = (float)i.left;
  *right = (float)i.right;
}
int ios_ui_brightness_get(void) {
  if ([NSThread isMainThread]) { /* (the app's own loop: read it now) */
    int now = (int)(UIScreen.mainScreen.brightness * 100 + .5);
    atomic_store(&bright, now);
    return now;
  }
  int b = atomic_load(&bright);
  on_main(^{
    atomic_store(&bright, (int)(UIScreen.mainScreen.brightness * 100 + .5));
  });
  return b;
}
int ios_ui_brightness_set(int pct) {
  if (pct > 100)
    pct = 100;
  atomic_store(&bright, pct);
  on_main(^{
    UIScreen.mainScreen.brightness = pct / 100.0;
  });
  return 1;
}
int ios_ui_volume_get(void) {
  return (int)([AVAudioSession sharedInstance].outputVolume * 100 + .5);
}
int ios_ui_open_url(const char *url) {
  NSURL *u = [NSURL URLWithString:[NSString stringWithUTF8String:url]];
  if (!u)
    return 0;
  on_main(^{
    [UIApplication.sharedApplication openURL:u options:@{} completionHandler:nil];
  });
  return 1;
}
/* another app's own link (altstore://, sidestore://), opened only when an app that handles it is installed: canOpenURL
   knows the scheme only when the Info.plist lists it under LSApplicationQueriesSchemes (packaging/ios/Info.plist).
   1 when it was opened */
int ios_ui_open_if_handled(const char *url) {
  NSURL *u = [NSURL URLWithString:[NSString stringWithUTF8String:url]];
  if (!u)
    return 0;
  __block BOOL can = NO;
  void (^ask)(void) = ^{
    can = [UIApplication.sharedApplication canOpenURL:u];
  };
  if ([NSThread isMainThread])
    ask();
  else
    dispatch_sync(dispatch_get_main_queue(), ask);
  if (!can)
    return 0;
  on_main(^{
    [UIApplication.sharedApplication openURL:u options:@{} completionHandler:nil];
  });
  return 1;
}

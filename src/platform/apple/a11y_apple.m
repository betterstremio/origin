/* VoiceOver (iPhone, iPad, Apple TV, Mac): whether it runs, and words for it to read out (core/a11y.c) */
#include <TargetConditionals.h>
#if TARGET_OS_OSX
#import <Cocoa/Cocoa.h>
#else
#import <UIKit/UIKit.h>
#endif
#include "platform/plat.h"

int plat_screen_reader(void) {
#if TARGET_OS_OSX
  return NSWorkspace.sharedWorkspace.isVoiceOverEnabled ? 1 : 0;
#else
  return UIAccessibilityIsVoiceOverRunning() ? 1 : 0;
#endif
}
void plat_announce(const char *utf8) {
  NSString *s = utf8 ? [NSString stringWithUTF8String:utf8] : nil;
  if (!s.length)
    return;
  dispatch_async(dispatch_get_main_queue(), ^{
#if TARGET_OS_OSX
    id el = NSApp.mainWindow ? (id)NSApp.mainWindow : (id)NSApp;
    NSAccessibilityPostNotificationWithUserInfo(
        el, NSAccessibilityAnnouncementRequestedNotification,
        @{NSAccessibilityAnnouncementKey : s, NSAccessibilityPriorityKey : @(NSAccessibilityPriorityHigh)});
#else
    UIAccessibilityPostNotification(UIAccessibilityAnnouncementNotification, s);
#endif
  });
}

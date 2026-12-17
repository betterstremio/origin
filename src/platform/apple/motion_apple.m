/* The system's "Reduce motion" (Accessibility > Motion on iPhone, iPad and Apple TV; Accessibility > Display on a Mac),
   for app_motion_reduced(): the default of Appearance > Reduce motion */
#include <TargetConditionals.h>
#if TARGET_OS_OSX
#import <Cocoa/Cocoa.h>
#else
#import <UIKit/UIKit.h>
#endif
#include "platform/plat.h"

int plat_reduce_motion(void) {
#if TARGET_OS_OSX
  return [[NSWorkspace sharedWorkspace] accessibilityDisplayShouldReduceMotion] ? 1 : 0;
#else
  return UIAccessibilityIsReduceMotionEnabled() ? 1 : 0;
#endif
}

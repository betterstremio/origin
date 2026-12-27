/* VoiceOver on the iPhone and the iPad: the app draws its pages itself, so UIKit knows of one view and nothing in it.
   core/reader.c keeps the list of what is on the screen; here each item is an accessibility element of SDL's view, kept
   as the same object for as long as the thing is there, so VoiceOver stays on it while a page scrolls. What the person
   does with an element goes back to the app, which does it before its next frame. All on the main thread, the app's own
   loop. */
#import <UIKit/UIKit.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_syswm.h>
#include "core/i18n.h"
#include "core/reader.h"
#include "platform/plat.h"
#include "ui/gfx.h"

@interface SBReadElement : UIAccessibilityElement
@property(nonatomic) unsigned rid;
@property(nonatomic) int flags;
@property(nonatomic) CGRect place; /* in the view */
@end
@implementation SBReadElement
- (CGRect)accessibilityFrame { /* (asked each time: the view may have turned or moved up for the keyboard since) */
  UIView *v = self.accessibilityContainer;
  return [v isKindOfClass:UIView.class] ? UIAccessibilityConvertFrameToScreenCoordinates(self.place, v) : CGRectZero;
}
- (BOOL)accessibilityActivate {
  if (!(self.flags & READ_BUTTON))
    return NO;
  reader_do(READ_DO_TAP, self.rid, 0);
  return YES;
}
- (void)accessibilityIncrement {
  reader_do(READ_DO_UP, self.rid, 0);
}
- (void)accessibilityDecrement {
  reader_do(READ_DO_DOWN, self.rid, 0);
}
- (void)accessibilityElementDidBecomeFocused {
  reader_do(READ_DO_SEEN, self.rid, 0);
}
- (BOOL)accessibilityPerformEscape { /* two fingers, a Z */
  reader_do(READ_DO_BACK, 0, 0);
  return YES;
}
- (BOOL)accessibilityPerformMagicTap { /* two fingers, twice: the film; with none open the system's (its music) */
  if (!reader_film())
    return NO;
  reader_do(READ_DO_PLAY, 0, 0);
  return YES;
}
- (BOOL)accessibilityScroll:(UIAccessibilityScrollDirection)d {
  int dir = d == UIAccessibilityScrollDirectionDown || d == UIAccessibilityScrollDirectionNext       ? 0
            : d == UIAccessibilityScrollDirectionUp || d == UIAccessibilityScrollDirectionPrevious ? 1
            : d == UIAccessibilityScrollDirectionRight                                              ? 2
                                                                                                    : 3;
  reader_do(READ_DO_SCROLL, 0, dir);
  UIAccessibilityPostNotification(UIAccessibilityPageScrolledNotification, nil);
  return YES;
}
- (BOOL)held:(UIAccessibilityCustomAction *)a {
  reader_do(READ_DO_HOLD, self.rid, 0);
  return YES;
}
@end

static NSMutableDictionary<NSNumber *, SBReadElement *> *made;
static SDL_Window *win;
void ios_reader_window(SDL_Window *w) {
  win = w;
}
static UIView *app_view(void) {
  SDL_SysWMinfo i;
  SDL_VERSION(&i.version);
  if (!win || !SDL_GetWindowWMInfo(win, &i) || i.subsystem != SDL_SYSWM_UIKIT)
    return nil;
  return i.info.uikit.window.rootViewController.view;
}
static void fill(SBReadElement *e, const ReadItem *r, CGRect f) {
  NSString *words = [NSString stringWithUTF8String:r->label] ?: @"";
  if (r->flags & READ_ADJUST) { /* (the bar: its place is what changes) */
    e.accessibilityLabel = [NSString stringWithUTF8String:T("Position")];
    e.accessibilityValue = words;
  } else {
    if (![e.accessibilityLabel isEqualToString:words])
      e.accessibilityLabel = words;
    e.accessibilityValue = nil;
  }
  UIAccessibilityTraits t = r->flags & READ_ADJUST   ? UIAccessibilityTraitAdjustable
                            : r->flags & READ_FIELD  ? UIAccessibilityTraitSearchField
                            : r->flags & READ_BUTTON ? UIAccessibilityTraitButton
                                                     : UIAccessibilityTraitStaticText;
  if (r->flags & READ_ON)
    t |= UIAccessibilityTraitSelected;
  e.accessibilityTraits = t;
  e.place = f;
  if (e.flags != r->flags || !e.accessibilityCustomActions) {
    e.flags = r->flags;
    e.accessibilityCustomActions =
        r->flags & READ_HOLD
            ? @[ [[UIAccessibilityCustomAction alloc] initWithName:[NSString stringWithUTF8String:T("More options")]
                                                            target:e
                                                          selector:@selector(held:)] ]
            : @[];
  }
}
void plat_reader_changed(int how) {
  UIView *v = app_view();
  if (!v)
    return;
  if (!how) {
    v.accessibilityElements = nil;
    made = nil;
    return;
  }
  if (how == 1) {
    static ReadItem r[200];
    int n = reader_items(r, 200), vx, vy, vw, vh, pw = 0, ph = 0;
    gfx_viewport(&vx, &vy, &vw, &vh);
    SDL_GL_GetDrawableSize(win, &pw, &ph);
    if (pw < 1 || ph < 1)
      return;
    CGSize s = v.bounds.size;
    NSMutableArray *all = [NSMutableArray arrayWithCapacity:n + 1];
    NSMutableDictionary *kept = [NSMutableDictionary dictionaryWithCapacity:n];
    for (int i = 0; i < n; i++) {
      NSNumber *key = @(r[i].id);
      SBReadElement *e = made[key];
      if (!e || e.accessibilityContainer != v) {
        e = [[SBReadElement alloc] initWithAccessibilityContainer:v];
        e.rid = r[i].id;
      }
      CGFloat kx = s.width / pw, ky = s.height / ph;
      fill(e, &r[i],
           CGRectMake((vx + r[i].x * vw / SB_W) * kx, (vy + r[i].y * vh / SB_H) * ky, r[i].w * vw / SB_W * kx,
                      r[i].h * vh / SB_H * ky));
      kept[key] = e;
      [all addObject:e];
    }
    for (UIView *u in v.subviews) /* (the system's own button over the film: AirPlay) */
      if (!u.hidden && u.alpha > 0.5 && u.bounds.size.width >= 20 && u.bounds.size.width < s.width / 2)
        [all addObject:u];
    made = kept;
    v.accessibilityElements = all;
    return;
  }
  UIAccessibilityPostNotification(how == 3 ? UIAccessibilityScreenChangedNotification
                                           : UIAccessibilityLayoutChangedNotification,
                                  nil);
}

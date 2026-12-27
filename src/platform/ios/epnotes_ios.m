/* New episodes, said by the phone on the day they come out (core/epnotes.c, plat.h). The system keeps the list and says
   each one at its time, with the app closed too. A tap opens the title's page as an origin:// link would. While the app
   is in front nothing is shown: Continue Watching has the episode. */
#import <UIKit/UIKit.h>
#import <UserNotifications/UserNotifications.h>
#include "core/app.h"
#include "platform/plat.h"
#include <stdatomic.h>

static atomic_int allowed = -1;

@interface EpNotes : NSObject <UNUserNotificationCenterDelegate>
@end
@implementation EpNotes
/* the delegate has to be there when the start ends: a tap that started the app is handed over then, before our main() */
+ (void)load {
  static EpNotes *one;
  one = [EpNotes new];
  [NSNotificationCenter.defaultCenter addObserverForName:UIApplicationDidFinishLaunchingNotification
                                                  object:nil
                                                   queue:nil
                                              usingBlock:^(NSNotification *n) {
                                                UNUserNotificationCenter.currentNotificationCenter.delegate = one;
                                              }];
}
- (void)userNotificationCenter:(UNUserNotificationCenter *)center
    didReceiveNotificationResponse:(UNNotificationResponse *)r
             withCompletionHandler:(void (^)(void))done {
  NSString *id_ = r.notification.request.content.userInfo[@"id"];
  if ([r.actionIdentifier isEqualToString:UNNotificationDefaultActionIdentifier] && [id_ isKindOfClass:NSString.class])
    app_link([NSString stringWithFormat:@"origin://detail/series/%@", id_].UTF8String);
  done();
}
@end

void plat_ep_notes(const char *list) {
  NSArray<NSString *> *lines = [[NSString stringWithUTF8String:list] ?: @"" componentsSeparatedByString:@"\n"];
  UNUserNotificationCenter *c = UNUserNotificationCenter.currentNotificationCenter;
  [c removeAllPendingNotificationRequests];
  int n = 0;
  for (NSUInteger i = 1; i < lines.count; i++) {
    NSArray<NSString *> *f = [lines[i] componentsSeparatedByString:@"\t"];
    if (f.count != 4)
      continue;
    UNMutableNotificationContent *m = [UNMutableNotificationContent new];
    m.title = f[2];
    m.body = f[3];
    m.sound = UNNotificationSound.defaultSound;
    m.threadIdentifier = @"episodes";
    m.userInfo = @{ @"id" : f[0] };
    NSCalendar *greg = [NSCalendar calendarWithIdentifier:NSCalendarIdentifierGregorian];
    NSDateComponents *at = [greg components:NSCalendarUnitYear | NSCalendarUnitMonth | NSCalendarUnitDay |
                                            NSCalendarUnitHour | NSCalendarUnitMinute
                                   fromDate:[NSDate dateWithTimeIntervalSince1970:f[1].doubleValue]];
    at.calendar = greg;
    UNCalendarNotificationTrigger *when = [UNCalendarNotificationTrigger triggerWithDateMatchingComponents:at repeats:NO];
    [c addNotificationRequest:[UNNotificationRequest requestWithIdentifier:f[0] content:m trigger:when]
        withCompletionHandler:^(NSError *e) {
          if (e)
            fprintf(stderr, "[epnotes] not taken: %s\n", e.localizedDescription.UTF8String);
        }];
    n++;
  }
  fprintf(stderr, "[epnotes] %d to come\n", n);
}
void plat_ep_notes_ask(void) {
  atomic_store(&allowed, -1);
  [UNUserNotificationCenter.currentNotificationCenter
      requestAuthorizationWithOptions:UNAuthorizationOptionAlert | UNAuthorizationOptionSound
                    completionHandler:^(BOOL yes, NSError *e) {
                      atomic_store(&allowed, yes ? 1 : 0);
                    }];
}
int plat_ep_notes_ok(void) {
  return atomic_load(&allowed);
}

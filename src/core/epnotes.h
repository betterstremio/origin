/* Settings > Appearance > "Tell me about new episodes" (SB_EP_NOTES in target.h; iPhone, iPad, Android phones and
   tablets; off by default): the phone's own notice when the next episode of a series the viewer is up to date with
   comes out. No server and nothing in the background: the days are known beforehand (Continue Watching counts down to
   them), so the system is given a list to say later, made again whenever it changes. It is the list of the profile
   in use; one where the switch is off, or a Kids profile, leaves the list of the profile before it as it is. Empty
   when signed out, or once the switch is off in the profile the list is of. A tap opens the title
   (origin://detail/series/<id>) */
#ifndef SB_EPNOTES_H
#define SB_EPNOTES_H
#include <time.h>

#define EP_NOTES_MAX 16
void epnotes_tick(void); /* every frame */
void epnotes_away(void); /* while the app goes to the back: the last look */
void epnotes_switched(void); /* the switch was just moved: on asks the system for its permission */

/* when to say it: once the episode is out, by day (8 to 23 h). A time of midnight UTC is a date alone, as everywhere
   (core/upnext.h): the morning of the day it names */
static inline time_t epnote_when(time_t airs) {
  struct tm t;
  if (airs % 86400 == 0) {
    gmtime_r(&airs, &t);
    t.tm_hour = 9;
  } else {
    localtime_r(&airs, &t);
    if (t.tm_hour >= 8 && t.tm_hour < 23)
      return airs;
    t.tm_mday += t.tm_hour >= 23;
    t.tm_hour = 8;
  }
  t.tm_min = t.tm_sec = 0;
  t.tm_isdst = -1;
  return mktime(&t);
}
#endif

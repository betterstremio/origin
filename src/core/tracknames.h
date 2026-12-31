/* Tracks in a file that the list would show with the same name: what has to be added to tell them apart. A release
   group's name on every one ("BTM", "BTM", "BTM") says nothing of which is in which language. */
#ifndef SB_TRACKNAMES_H
#define SB_TRACKNAMES_H
#include "core/video.h"
#include <string.h>
#include <strings.h>

enum { TN_LANG = 1, TN_NUMBER = 2 }; /* its language; its number among the file's tracks */
static inline int tn_named(const VidTrack *t) {
  return t->name[0] && strcmp(t->name, "#");
}
static inline int tn_untold(const char *lang) {
  return !*lang || !strncasecmp(lang, "und", 3);
}
static inline int tn_add(const VidTrack *t, int n, int i) {
  int same = 0, twin = 0;
  for (int k = 0; k < n; k++) {
    if (k == i || tn_named(&t[k]) != tn_named(&t[i]) || (tn_named(&t[i]) && strcasecmp(t[k].name, t[i].name)))
      continue;
    same = 1;
    if (!strcasecmp(t[k].lang, t[i].lang) || (tn_untold(t[k].lang) && tn_untold(t[i].lang)))
      twin = 1;
  }
  if (!tn_named(&t[i])) /* (shown by its language, and with none by its number already) */
    return twin && !tn_untold(t[i].lang) ? TN_NUMBER : 0;
  return (same && !tn_untold(t[i].lang) ? TN_LANG : 0) | (twin ? TN_NUMBER : 0);
}
#endif

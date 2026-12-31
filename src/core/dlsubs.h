/* The subtitles kept beside a downloaded film or episode, so that it has them without a network. The viewer's subtitle
 * language only, three files at most, as they came, in one file. App thread only. */
#ifndef SB_DLSUBS_H
#define SB_DLSUBS_H
#include "core/subs.h"
int dlsubs_due(const char *file); /* none kept yet, in another language, or none was found a day ago or longer */
/* asks the source's own list, the addons and OpenSubtitles, and keeps what is found in the file */
void dlsubs_start(const SubQuery *q, const SubEntry *own, int nown, const char *file);
int dlsubs_pump(void); /* 1: under way; once at its end 2 (kept, or there are none) or -1 (nobody answered); 0: idle */
void dlsubs_stop(void);
int dlsubs_list(const char *file, SubEntry **out); /* malloc'd; subs_load reads their addresses */
#endif

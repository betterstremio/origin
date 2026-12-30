/* Simkl's "Plan to Watch" and "Watching" shown in My List (Settings > Account, off until it is asked for). The titles
   are only shown: they are never put in the library, so they never reach the Stremio or Nuvio account, and whatever
   Simkl answers can take nothing out of it. A title saved here is added to Plan to Watch when Simkl has it under no
   status yet. Nothing is ever removed at Simkl. */
#ifndef SB_SIMKL_LISTS_H
#define SB_SIMKL_LISTS_H
#include "cJSON.h"
#define SIMKL_LISTS_KEY "simklList" /* the setting, each profile's own */
#define SIMKL_LISTS_DATA "simklLists" /* what Simkl answered last, for that profile */

void simkl_lists_tick(void); /* once per frame */
void simkl_lists_want(void); /* the viewer is here: look again, if the last look is half an hour old */
void simkl_lists_switched(void); /* the setting changed */
void simkl_lists_forget(void); /* disconnected: the setting and the kept answer go */
/* the titles to show, each once, as library items (_id, type, name, year, _ctime, _mtime, simkl: the status). The
   caller leaves out the ones the library has. They belong to the store: use them at once. */
unsigned simkl_lists_version(void); /* moves when what is shown changed other than by the viewer's own removal */
int simkl_lists_count(void);
const cJSON *simkl_lists_at(int i);
int simkl_lists_has(const char *id);
void simkl_lists_hide(const char *id); /* taken off My List here: not shown again until it is added anew at Simkl */
void simkl_lists_saved(const char *id, const char *type); /* saved here */
#endif

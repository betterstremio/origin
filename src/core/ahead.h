/* Addon answers asked for a little before they are needed: the next episode's stream lists, while this one ends. An
   addon can take ten seconds or more to list its streams, and the viewer used to wait for all of it between two
   episodes. Each answer is used once, by the first lookup that asks for the same address. Main thread only. */
#ifndef SB_AHEAD_H
#define SB_AHEAD_H
#include "core/net.h"

#define AHEAD_KEEP_S 600 /* older than this, it is asked for again: a debrid link in it may have run out */
#define AHEAD_MAX_BYTES (3 * 1024 * 1024) /* kept in all: a list over what is left of this is not kept */

void ahead_ask(const char *url, int timeoutMs); /* on the previews' lane: a film that plays is not held up */
/* As net_get_timeout, but from what was asked ahead when it is there: cb gets that answer on a later frame, or as it
   comes when it is still on its way (asked anew when it then fails). 0: no record for the request, cb is never called
 */
unsigned ahead_get(const char *url, int timeoutMs, NetCb cb, void *ud);
void ahead_clear(void); /* what nobody asked for goes; a lookup that waits still gets its answer */
#endif

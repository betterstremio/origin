#ifndef SB_HISTORY_H
#define SB_HISTORY_H
#include "core/net.h"
enum { HISTORY_OFF, HISTORY_TRAKT, HISTORY_SIMKL };
int history_service(void);
int history_registered(int service); /* this build, or this device's history-apps.json, has an app for it */
void history_connect(int service, void (*changed)(void));
void history_cancel(void);
void history_disconnect(void);
void history_completed(const char *imdb, int series, int season, int episode);
/* Simkl's lists (core/simkl_lists.c). ready: 1 when the profile's token can be used now; ask: else a new one is asked
   for. owner: changes with the grant (0: none), not when its token is renewed. send: a GET, or a POST of body; 0: not
   sent */
int history_simkl_ready(int ask);
unsigned history_simkl_owner(void);
unsigned history_simkl_send(const char *path, const char *query, const char *body, NetCb cb, void *ud);
#endif

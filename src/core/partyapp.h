/* Nuvio's Watch Together joined to this app: the party (core/party.h) bound to the account's session (core/nuvio.h),
   the Realtime socket (core/wsconn.h) and the player (screens/player.h). Off until Settings > Account > Watch Together
   is switched on, and only with a Nuvio account in use. One party at a time. Everything here runs on the main thread.
 */
#ifndef SB_PARTYAPP_H
#define SB_PARTYAPP_H
#include "core/party.h"

/* the switch is on, a Nuvio account is signed in, and this build has Nuvio's keys */
int partyapp_enabled(void);
/* why it cannot be used when it cannot: "" when it can; else a sentence, translated */
const char *partyapp_unavailable(void);

enum { PARTYAPP_NO_KEYS = 100 }; /* an error besides core/party.h's PERR_* */
typedef void (*PartyAppCb)(int err, void *ud); /* PERR_NONE or an error, once */
double partyapp_start(const char *key);
void partyapp_result(int err, void *ud);
void partyapp_join(const char *text, PartyAppCb cb, void *ud); /* a code, or an invite pasted whole */
void partyapp_create(PartyAppCb cb, void *ud); /* a party for the film that plays */
void partyapp_leave(void);
void partyapp_end(void); /* the host: ends it for everyone */
void partyapp_set_host_only(int on);
void partyapp_catch_up(void);
int partyapp_user_seek(double sec); /* before every seek the viewer makes: 0 when it is not to be done (core/party.h) */
void partyapp_remove(const char *memberId);
const char *partyapp_error_text(int err); /* translated, for a toast */

int partyapp_active(void);
int partyapp_info(PartyInfo *out); /* 1 and the party's state when one is on */
unsigned partyapp_serial(void); /* moves when what the screens show has changed */

void partyapp_tick(void); /* once a frame */
void partyapp_stop(void); /* leave and let go at once (a sign-out, an account switch) */
#endif

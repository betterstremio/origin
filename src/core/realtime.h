/* Supabase Realtime (the Phoenix channel protocol, vsn 1.0.0: one JSON object per WebSocket text frame) as far as the
   Watch Together needs it: ONE private channel on one socket, with broadcast and presence. A pure state machine: the
   socket and the clock are the caller's (every call takes "now" in ms and the rest comes through hooks), so
   tests/realtime drives it with recorded frames. All calls come from one thread.

   What it does: asks for a connection, joins "realtime:<topic>" with the session token, answers the 15 s heartbeat and
   treats a heartbeat that went unanswered as a dead socket, rejoins when the channel is closed or errors, reconnects
   with a growing wait (3 s, 6 s, ... up to 30 s) after a lost socket, and tells the channel the new token when the
   session's has changed. */
#ifndef SB_REALTIME_H
#define SB_REALTIME_H
#include <stddef.h>

struct cJSON;

typedef struct {
  /* the socket (async): connect starts one and the caller later says rt_opened or rt_closed; a text frame to send
     (copied by the hook; 0 when it cannot be sent); close drops the socket (rt_closed is then not needed) */
  void (*connect)(void *ud);
  int (*send)(void *ud, const char *text);
  void (*close)(void *ud);
  /* the session's access token into out (cap bytes); 0 when there is none */
  int (*token)(void *ud, char *out, size_t cap);
  /* the channel joined (1) or no longer (0) */
  void (*on_status)(void *ud, int subscribed);
  /* a broadcast: its event name and payload (valid during the call only) */
  void (*on_broadcast)(void *ud, const char *event, const struct cJSON *payload);
  /* who is here: objects of member key -> that member's tracked state. The first call after a join has everyone
     (joins) and no leaves; then only the changes */
  void (*on_presence)(void *ud, const struct cJSON *joins, const struct cJSON *leaves);
  void *ud;
} RtHooks;

enum { RT_IDLE, RT_WAIT, RT_CONNECTING, RT_JOINING, RT_SUBSCRIBED };

typedef struct Realtime Realtime;
Realtime *rt_new(const RtHooks *hooks);
void rt_free(Realtime *rt);

/* The channel "realtime:<topic>" (private), with this presence key. Starts connecting at once. */
void rt_open(Realtime *rt, const char *topic, const char *presenceKey, long long now);
/* Leaves the channel and drops the socket; nothing is reconnected until rt_open. */
void rt_stop(Realtime *rt);

/* What the socket did */
void rt_opened(Realtime *rt, long long now);
void rt_closed(Realtime *rt, long long now);
void rt_text(Realtime *rt, const char *msg, size_t n, long long now);
/* Timers: call about every 250 ms while open. */
void rt_tick(Realtime *rt, long long now);

/* Send; 0 when the channel is not joined (nothing is queued: the caller says it again after the next join). payload is
   borrowed for the call. */
int rt_broadcast(Realtime *rt, const char *event, const struct cJSON *payload);
int rt_track(Realtime *rt, const struct cJSON *state);

int rt_state(const Realtime *rt);
/* (the real timings; a test over a local socket builds with shorter ones) */
#ifndef RT_HEARTBEAT_MS
#define RT_HEARTBEAT_MS 15000
#endif
#ifndef RT_REPLY_MS
#define RT_REPLY_MS 10000
#endif
#ifndef RT_RETRY_MS
#define RT_RETRY_MS 3000
#endif
#ifndef RT_RETRY_MAX_MS
#define RT_RETRY_MAX_MS 30000
#endif
#endif

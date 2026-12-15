/* Supabase Realtime, the Phoenix channel protocol (realtime.h). */
#include "core/realtime.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TOKEN_MAX 4096

struct Realtime {
  RtHooks h;
  int state; /* RT_* */
  int socketUp; /* the socket is open (whatever the channel does) */
  int wanted; /* rt_open was called and rt_stop has not been */
  char *topic; /* "realtime:<name>" */
  char *key; /* the presence key */
  unsigned long ref;
  char joinRef[24];
  long long retryAt; /* RT_WAIT: when to connect or join again */
  int failures; /* in a row: the wait grows with it */
  long long joinSentAt;
  long long nextBeat;
  char pending[24]; /* the heartbeat not answered yet ("" when none) */
  char token[TOKEN_MAX]; /* the access token the channel last got */
  int announced; /* on_status last said subscribed */
};

Realtime *rt_new(const RtHooks *hooks) {
  Realtime *rt = calloc(1, sizeof *rt);
  if (rt)
    rt->h = *hooks;
  return rt;
}
void rt_free(Realtime *rt) {
  if (!rt)
    return;
  free(rt->topic);
  free(rt->key);
  memset(rt->token, 0, sizeof rt->token);
  free(rt);
}
int rt_state(const Realtime *rt) {
  return rt->state;
}

static void announce(Realtime *rt, int subscribed) {
  if (rt->announced == subscribed)
    return;
  rt->announced = subscribed;
  if (rt->h.on_status)
    rt->h.on_status(rt->h.ud, subscribed);
}
static const char *next_ref(Realtime *rt, char *out) {
  snprintf(out, 24, "%lu", ++rt->ref);
  return out;
}
/* one frame: {"topic","event","payload","ref","join_ref"} (ref NULL: null; payload borrowed) */
static int push(Realtime *rt, const char *topic, const char *event, cJSON *payload, const char *ref,
                const char *joinRef) {
  cJSON *m = cJSON_CreateObject();
  if (!m) {
    cJSON_Delete(payload);
    return 0;
  }
  cJSON_AddStringToObject(m, "topic", topic);
  cJSON_AddStringToObject(m, "event", event);
  cJSON_AddItemToObject(m, "payload", payload ? payload : cJSON_CreateObject());
  if (ref)
    cJSON_AddStringToObject(m, "ref", ref);
  else
    cJSON_AddNullToObject(m, "ref");
  if (joinRef && *joinRef)
    cJSON_AddStringToObject(m, "join_ref", joinRef);
  char *t = cJSON_PrintUnformatted(m);
  cJSON_Delete(m);
  if (!t)
    return 0;
  int ok = rt->h.send(rt->h.ud, t);
  free(t); /* (a frame with the session token in it: the copy the hook made is its own) */
  return ok;
}

/* the socket is gone (it closed, or it is to be): the channel with it; try again later */
static void lost(Realtime *rt, long long now) {
  rt->socketUp = 0;
  rt->pending[0] = 0;
  announce(rt, 0);
  if (!rt->wanted) {
    rt->state = RT_IDLE;
    return;
  }
  int shift = rt->failures < 4 ? rt->failures : 4;
  long long wait = (long long)RT_RETRY_MS << shift;
  if (wait > RT_RETRY_MAX_MS)
    wait = RT_RETRY_MAX_MS;
  rt->failures++;
  rt->state = RT_WAIT;
  rt->retryAt = now + wait;
}
static void drop_socket(Realtime *rt, long long now) {
  if (rt->socketUp || rt->state == RT_CONNECTING)
    rt->h.close(rt->h.ud);
  lost(rt, now);
}

static void join(Realtime *rt, long long now) {
  cJSON *cfg = cJSON_CreateObject(), *b = cJSON_AddObjectToObject(cfg, "broadcast"),
        *p = cJSON_AddObjectToObject(cfg, "presence");
  cJSON_AddFalseToObject(b, "ack");
  cJSON_AddFalseToObject(b, "self");
  cJSON_AddStringToObject(p, "key", rt->key ? rt->key : "");
  cJSON_AddTrueToObject(p, "enabled");
  cJSON_AddArrayToObject(cfg, "postgres_changes");
  cJSON_AddTrueToObject(cfg, "private");
  cJSON *pl = cJSON_CreateObject();
  cJSON_AddItemToObject(pl, "config", cfg);
  char tok[TOKEN_MAX];
  if (rt->h.token && rt->h.token(rt->h.ud, tok, sizeof tok) && tok[0]) {
    cJSON_AddStringToObject(pl, "access_token", tok);
    snprintf(rt->token, sizeof rt->token, "%s", tok);
  } else
    rt->token[0] = 0;
  memset(tok, 0, sizeof tok);
  next_ref(rt, rt->joinRef);
  rt->state = RT_JOINING;
  rt->joinSentAt = now;
  if (!push(rt, rt->topic, "phx_join", pl, rt->joinRef, rt->joinRef))
    drop_socket(rt, now);
}

void rt_open(Realtime *rt, const char *topic, const char *presenceKey, long long now) {
  free(rt->topic);
  free(rt->key);
  size_t n = strlen(topic) + 16;
  rt->topic = malloc(n);
  rt->key = strdup(presenceKey ? presenceKey : "");
  if (!rt->topic || !rt->key)
    return;
  snprintf(rt->topic, n, "realtime:%s", topic);
  rt->wanted = 1;
  rt->failures = 0;
  if (rt->socketUp) {
    join(rt, now);
    return;
  }
  rt->state = RT_CONNECTING;
  rt->h.connect(rt->h.ud);
}
void rt_stop(Realtime *rt) {
  if (!rt->wanted && rt->state == RT_IDLE)
    return;
  rt->wanted = 0;
  if (rt->socketUp && rt->topic && rt->state >= RT_JOINING) {
    char r[24];
    push(rt, rt->topic, "phx_leave", NULL, next_ref(rt, r), rt->joinRef); /* (best effort: the socket goes next) */
  }
  if (rt->socketUp || rt->state == RT_CONNECTING)
    rt->h.close(rt->h.ud);
  rt->socketUp = 0;
  rt->pending[0] = 0;
  rt->state = RT_IDLE;
  announce(rt, 0);
}

void rt_opened(Realtime *rt, long long now) {
  if (!rt->wanted || rt->state != RT_CONNECTING) {
    if (!rt->wanted)
      rt->h.close(rt->h.ud);
    return;
  }
  rt->socketUp = 1;
  rt->nextBeat = now + RT_HEARTBEAT_MS;
  rt->pending[0] = 0;
  join(rt, now);
}
void rt_closed(Realtime *rt, long long now) {
  if (!rt->socketUp && rt->state != RT_CONNECTING)
    return;
  lost(rt, now);
}

/* a presence entry's state: the first of its metas, without Phoenix's own bookkeeping */
static cJSON *presence_states(const cJSON *src) {
  cJSON *out = cJSON_CreateObject();
  if (!out || !cJSON_IsObject(src))
    return out;
  for (const cJSON *e = src->child; e; e = e->next) {
    const cJSON *metas = cJSON_GetObjectItemCaseSensitive(e, "metas");
    const cJSON *meta = cJSON_IsArray(metas) ? cJSON_GetArrayItem(metas, 0) : NULL;
    if (!cJSON_IsObject(meta) || !e->string)
      continue;
    cJSON *st = cJSON_Duplicate(meta, 1);
    if (!st)
      continue;
    cJSON_DeleteItemFromObjectCaseSensitive(st, "phx_ref");
    cJSON_DeleteItemFromObjectCaseSensitive(st, "phx_ref_prev");
    cJSON_AddItemToObject(out, e->string, st);
  }
  return out;
}
static const char *str_of(const cJSON *o, const char *k) {
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
  return cJSON_IsString(v) ? v->valuestring : NULL;
}
/* the channel was closed or errored on the server: join again after a wait (the socket stays) */
static void channel_lost(Realtime *rt, long long now) {
  announce(rt, 0);
  if (!rt->wanted)
    return;
  int shift = rt->failures < 4 ? rt->failures : 4;
  long long wait = (long long)RT_RETRY_MS << shift;
  rt->failures++;
  rt->state = RT_WAIT;
  rt->retryAt = now + (wait > RT_RETRY_MAX_MS ? RT_RETRY_MAX_MS : wait);
}

void rt_text(Realtime *rt, const char *msg, size_t n, long long now) {
  cJSON *m = cJSON_ParseWithLength(msg, n);
  if (!cJSON_IsObject(m)) {
    cJSON_Delete(m);
    return;
  }
  const char *topic = str_of(m, "topic"), *event = str_of(m, "event"), *ref = str_of(m, "ref");
  const cJSON *payload = cJSON_GetObjectItemCaseSensitive(m, "payload");
  if (!topic || !event) {
    cJSON_Delete(m);
    return;
  }
  if (!strcmp(topic, "phoenix")) {
    if (ref && !strcmp(ref, rt->pending))
      rt->pending[0] = 0;
    cJSON_Delete(m);
    return;
  }
  if (!rt->topic || strcmp(topic, rt->topic)) {
    cJSON_Delete(m);
    return;
  }
  if (!strcmp(event, "phx_reply")) {
    if (ref && rt->state == RT_JOINING && !strcmp(ref, rt->joinRef)) {
      const char *status = str_of(payload, "status");
      if (status && !strcmp(status, "ok")) {
        rt->state = RT_SUBSCRIBED;
        rt->failures = 0;
        announce(rt, 1);
      } else
        channel_lost(rt, now);
    }
  } else if (!strcmp(event, "system")) {
    const char *status = str_of(payload, "status");
    if (status && !strcmp(status, "ok") && rt->state == RT_JOINING) {
      rt->state = RT_SUBSCRIBED;
      rt->failures = 0;
      announce(rt, 1);
    }
  } else if (!strcmp(event, "phx_close") || !strcmp(event, "phx_error")) {
    const char *jr = str_of(m, "join_ref");
    if (!(jr && rt->joinRef[0] && strcmp(jr, rt->joinRef))) /* (one of an earlier join: not ours any more) */
      channel_lost(rt, now);
  } else if (!strcmp(event, "broadcast")) {
    const char *name = str_of(payload, "event");
    const cJSON *body = cJSON_GetObjectItemCaseSensitive(payload, "payload");
    if (name && rt->h.on_broadcast) {
      cJSON *empty = cJSON_IsObject(body) ? NULL : cJSON_CreateObject();
      rt->h.on_broadcast(rt->h.ud, name, empty ? empty : body);
      cJSON_Delete(empty);
    }
  } else if (!strcmp(event, "presence_state")) {
    cJSON *joins = presence_states(payload), *leaves = cJSON_CreateObject();
    if (rt->h.on_presence && joins && leaves)
      rt->h.on_presence(rt->h.ud, joins, leaves);
    cJSON_Delete(joins);
    cJSON_Delete(leaves);
  } else if (!strcmp(event, "presence_diff")) {
    cJSON *joins = presence_states(cJSON_GetObjectItemCaseSensitive(payload, "joins")),
          *leaves = presence_states(cJSON_GetObjectItemCaseSensitive(payload, "leaves"));
    /* (a leave carries no state of its own to keep: its key is what counts, so an entry with no metas is kept as {}) */
    const cJSON *src = cJSON_GetObjectItemCaseSensitive(payload, "leaves");
    if (cJSON_IsObject(src) && leaves)
      for (const cJSON *e = src->child; e; e = e->next)
        if (e->string && !cJSON_GetObjectItemCaseSensitive(leaves, e->string))
          cJSON_AddObjectToObject(leaves, e->string);
    if (rt->h.on_presence && joins && leaves)
      rt->h.on_presence(rt->h.ud, joins, leaves);
    cJSON_Delete(joins);
    cJSON_Delete(leaves);
  }
  cJSON_Delete(m);
}

void rt_tick(Realtime *rt, long long now) {
  if (!rt->wanted)
    return;
  if (rt->state == RT_WAIT && now >= rt->retryAt) {
    if (rt->socketUp)
      join(rt, now);
    else {
      rt->state = RT_CONNECTING;
      rt->h.connect(rt->h.ud);
    }
    return;
  }
  if (rt->state == RT_JOINING && now - rt->joinSentAt > RT_REPLY_MS) { /* no answer to the join: the socket is dead */
    drop_socket(rt, now);
    return;
  }
  if (rt->state == RT_CONNECTING || !rt->socketUp || now < rt->nextBeat)
    return;
  if (rt->pending[0]) { /* the last heartbeat was never answered */
    drop_socket(rt, now);
    return;
  }
  rt->nextBeat = now + RT_HEARTBEAT_MS;
  next_ref(rt, rt->pending);
  if (!push(rt, "phoenix", "heartbeat", NULL, rt->pending, NULL)) {
    drop_socket(rt, now);
    return;
  }
  if (rt->state != RT_SUBSCRIBED || !rt->h.token)
    return;
  char tok[TOKEN_MAX];
  if (rt->h.token(rt->h.ud, tok, sizeof tok) && tok[0] && strcmp(tok, rt->token)) { /* the session was renewed */
    snprintf(rt->token, sizeof rt->token, "%s", tok);
    cJSON *pl = cJSON_CreateObject();
    char r[24];
    cJSON_AddStringToObject(pl, "access_token", tok);
    push(rt, rt->topic, "access_token", pl, next_ref(rt, r), rt->joinRef);
  }
  memset(tok, 0, sizeof tok);
}

int rt_broadcast(Realtime *rt, const char *event, const cJSON *payload) {
  if (rt->state != RT_SUBSCRIBED)
    return 0;
  cJSON *pl = cJSON_CreateObject();
  if (!pl)
    return 0;
  cJSON_AddStringToObject(pl, "type", "broadcast");
  cJSON_AddStringToObject(pl, "event", event);
  if (payload)
    cJSON_AddItemReferenceToObject(pl, "payload", (cJSON *)payload); /* (a reference: the caller keeps it) */
  else
    cJSON_AddObjectToObject(pl, "payload");
  char r[24];
  return push(rt, rt->topic, "broadcast", pl, next_ref(rt, r), rt->joinRef);
}
int rt_track(Realtime *rt, const cJSON *state) {
  if (rt->state != RT_SUBSCRIBED)
    return 0;
  cJSON *pl = cJSON_CreateObject();
  if (!pl)
    return 0;
  cJSON_AddStringToObject(pl, "type", "presence");
  cJSON_AddStringToObject(pl, "event", "track");
  if (state)
    cJSON_AddItemReferenceToObject(pl, "payload", (cJSON *)state);
  else
    cJSON_AddObjectToObject(pl, "payload");
  char r[24];
  return push(rt, rt->topic, "presence", pl, next_ref(rt, r), rt->joinRef);
}

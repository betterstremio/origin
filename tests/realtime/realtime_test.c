/* core/realtime.c: the Phoenix channel protocol with a fake socket and a clock the test moves. The frames the server
   sends are written out as Supabase Realtime's clients expect them (Nuvio's NuvioTVSmart realtimeClient.js and its
   parity test, the shapes of phx_reply, presence_state, presence_diff and broadcast); no real server was asked. Run by
   tests/realtime/run.sh. */
#include "../../src/core/realtime.c"
#include <assert.h>

static int fails;
static void verdict(const char *what, int ok) {
  printf("  %-62s %s\n", what, ok ? "ok" : "FAIL");
  if (!ok)
    fails++;
}

/* ---- the fake world ---- */
static char *sent[64];
static int nSent, nConnect, nClose, sendOk = 1;
static char token[64] = "tok-1";
static int statusCalls, lastStatus = -1;
static char lastEvent[64];
static char *lastPayload;
static int nBroadcast;
static char *lastJoins, *lastLeaves;
static int nPresence;

static void h_connect(void *ud) {
  (void)ud;
  nConnect++;
}
static int h_send(void *ud, const char *t) {
  (void)ud;
  if (!sendOk)
    return 0;
  if (nSent < 64)
    sent[nSent++] = strdup(t);
  return 1;
}
static void h_close(void *ud) {
  (void)ud;
  nClose++;
}
static int h_token(void *ud, char *out, size_t cap) {
  (void)ud;
  if (!token[0])
    return 0;
  snprintf(out, cap, "%s", token);
  return 1;
}
static void h_status(void *ud, int s) {
  (void)ud;
  statusCalls++;
  lastStatus = s;
}
static void h_broadcast(void *ud, const char *ev, const cJSON *p) {
  (void)ud;
  snprintf(lastEvent, sizeof lastEvent, "%s", ev);
  free(lastPayload);
  lastPayload = cJSON_PrintUnformatted(p);
  nBroadcast++;
}
static void h_presence(void *ud, const cJSON *j, const cJSON *l) {
  (void)ud;
  free(lastJoins);
  free(lastLeaves);
  lastJoins = cJSON_PrintUnformatted(j);
  lastLeaves = cJSON_PrintUnformatted(l);
  nPresence++;
}
static void reset_world(void) {
  for (int i = 0; i < nSent; i++)
    free(sent[i]);
  nSent = nConnect = nClose = statusCalls = nBroadcast = nPresence = 0;
  sendOk = 1;
  lastStatus = -1;
  snprintf(token, sizeof token, "tok-1");
  free(lastPayload);
  free(lastJoins);
  free(lastLeaves);
  lastPayload = lastJoins = lastLeaves = NULL;
  lastEvent[0] = 0;
}
static Realtime *make(void) {
  RtHooks h = { h_connect, h_send, h_close, h_token, h_status, h_broadcast, h_presence, NULL };
  return rt_new(&h);
}
/* the last frame sent, parsed */
static cJSON *last_frame(void) {
  return nSent ? cJSON_Parse(sent[nSent - 1]) : NULL;
}
static const char *s(const cJSON *o, const char *k) {
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
  return cJSON_IsString(v) ? v->valuestring : "";
}
static int has_frame(const char *event) {
  for (int i = 0; i < nSent; i++) {
    cJSON *f = cJSON_Parse(sent[i]);
    int hit = !strcmp(s(f, "event"), event);
    cJSON_Delete(f);
    if (hit)
      return 1;
  }
  return 0;
}
static int count_frames(const char *event) {
  int n = 0;
  for (int i = 0; i < nSent; i++) {
    cJSON *f = cJSON_Parse(sent[i]);
    n += !strcmp(s(f, "event"), event);
    cJSON_Delete(f);
  }
  return n;
}
/* the ref of the last heartbeat sent */
static void last_heartbeat_ref(char *out) {
  out[0] = 0;
  for (int i = 0; i < nSent; i++) {
    cJSON *f = cJSON_Parse(sent[i]);
    if (!strcmp(s(f, "event"), "heartbeat"))
      snprintf(out, 24, "%s", s(f, "ref"));
    cJSON_Delete(f);
  }
}
static void server(Realtime *rt, const char *fmt, const char *a, const char *b, long long now) {
  char m[1024];
  snprintf(m, sizeof m, fmt, a, b);
  rt_text(rt, m, strlen(m), now);
}

int main(void) {
  /* ---- joining ---- */
  Realtime *rt = make();
  rt_open(rt, "watch-party:p1", "m1", 0);
  verdict("opening asks for a connection", nConnect == 1 && rt_state(rt) == RT_CONNECTING);
  verdict("nothing is sent before the socket is open", nSent == 0);
  rt_opened(rt, 100);
  cJSON *join = last_frame();
  verdict("the join: topic, event, refs", join && !strcmp(s(join, "topic"), "realtime:watch-party:p1") &&
                                              !strcmp(s(join, "event"), "phx_join") && s(join, "ref")[0] &&
                                              !strcmp(s(join, "ref"), s(join, "join_ref")));
  char *cfg = cJSON_PrintUnformatted(cJSON_GetObjectItem(cJSON_GetObjectItem(join, "payload"), "config"));
  verdict("the join's config is the one Nuvio's clients send",
          !strcmp(cfg, "{\"broadcast\":{\"ack\":false,\"self\":false},\"presence\":{\"key\":\"m1\",\"enabled\":true},"
                       "\"postgres_changes\":[],\"private\":true}"));
  free(cfg);
  verdict("the join carries the session token",
          !strcmp(s(cJSON_GetObjectItem(join, "payload"), "access_token"), "tok-1"));
  char joinRef[24];
  snprintf(joinRef, sizeof joinRef, "%s", s(join, "ref"));
  cJSON_Delete(join);
  cJSON *p = cJSON_CreateObject();
  cJSON_AddNumberToObject(p, "seq", 1);
  verdict("no broadcast before the join is answered", rt_broadcast(rt, "state", p) == 0 && !rt_track(rt, p));
  server(
      rt,
      "{\"topic\":\"realtime:watch-party:p1\",\"event\":\"phx_reply\",\"payload\":{\"status\":\"ok\",\"response\":{\"postgres_changes\":[]}},\"ref\":\"%s\",\"join_ref\":\"%s\"}",
      joinRef, joinRef, 150);
  verdict("the reply makes it subscribed, once", rt_state(rt) == RT_SUBSCRIBED && statusCalls == 1 && lastStatus == 1);

  /* ---- sending ---- */
  int before = nSent;
  verdict("a broadcast goes out", rt_broadcast(rt, "state", p) == 1 && nSent == before + 1);
  cJSON *f = last_frame();
  char *pl = cJSON_PrintUnformatted(cJSON_GetObjectItem(f, "payload"));
  verdict("its frame: type, event, payload",
          !strcmp(s(f, "event"), "broadcast") &&
              !strcmp(pl, "{\"type\":\"broadcast\",\"event\":\"state\",\"payload\":{\"seq\":1}}") &&
              !strcmp(s(f, "join_ref"), joinRef) && strcmp(s(f, "ref"), joinRef));
  free(pl);
  cJSON_Delete(f);
  cJSON *st = cJSON_CreateObject();
  cJSON_AddStringToObject(st, "member_id", "m1");
  cJSON_AddStringToObject(st, "status", "ready");
  verdict("a track goes out", rt_track(rt, st) == 1);
  f = last_frame();
  pl = cJSON_PrintUnformatted(cJSON_GetObjectItem(f, "payload"));
  verdict(
      "its frame: presence / track",
      !strcmp(s(f, "event"), "presence") &&
          !strcmp(
              pl,
              "{\"type\":\"presence\",\"event\":\"track\",\"payload\":{\"member_id\":\"m1\",\"status\":\"ready\"}}"));
  free(pl);
  cJSON_Delete(f);
  cJSON_Delete(st);
  cJSON_Delete(p);

  /* ---- receiving ---- */
  const char *ctl =
      "{\"topic\":\"realtime:watch-party:p1\",\"event\":\"broadcast\",\"payload\":{\"type\":\"broadcast\",\"event\":\"control\",\"payload\":{\"host_only\":true}},\"ref\":null}";
  rt_text(rt, ctl, strlen(ctl), 200);
  verdict("a broadcast reaches the hook with its payload",
          nBroadcast == 1 && !strcmp(lastEvent, "control") && !strcmp(lastPayload, "{\"host_only\":true}"));
  const char *noBody =
      "{\"topic\":\"realtime:watch-party:p1\",\"event\":\"broadcast\",\"payload\":{\"type\":\"broadcast\",\"event\":\"state_request\"},\"ref\":null}";
  rt_text(rt, noBody, strlen(noBody), 200);
  verdict("a broadcast with no body gives {}",
          nBroadcast == 2 && !strcmp(lastEvent, "state_request") && !strcmp(lastPayload, "{}"));
  const char *ps =
      "{\"topic\":\"realtime:watch-party:p1\",\"event\":\"presence_state\",\"payload\":{\"m2\":{\"metas\":[{\"phx_ref\":\"x\",\"member_id\":\"m2\",\"status\":\"loading\"}]}},\"ref\":null}";
  rt_text(rt, ps, strlen(ps), 200);
  verdict("presence_state: everyone as joins, Phoenix's bookkeeping removed",
          nPresence == 1 && !strcmp(lastJoins, "{\"m2\":{\"member_id\":\"m2\",\"status\":\"loading\"}}") &&
              !strcmp(lastLeaves, "{}"));
  const char *pd =
      "{\"topic\":\"realtime:watch-party:p1\",\"event\":\"presence_diff\",\"payload\":{\"joins\":{\"m3\":{\"metas\":[{\"phx_ref\":\"y\",\"phx_ref_prev\":\"w\",\"member_id\":\"m3\"}]}},\"leaves\":{\"m2\":{\"metas\":[{\"phx_ref\":\"x\"}]}}},\"ref\":null}";
  rt_text(rt, pd, strlen(pd), 200);
  verdict("presence_diff: joins and leaves", nPresence == 2 && !strcmp(lastJoins, "{\"m3\":{\"member_id\":\"m3\"}}") &&
                                                 !strcmp(lastLeaves, "{\"m2\":{}}"));
  const char *pd2 =
      "{\"topic\":\"realtime:watch-party:p1\",\"event\":\"presence_diff\",\"payload\":{\"joins\":{},\"leaves\":{\"m3\":{\"metas\":[]}}},\"ref\":null}";
  rt_text(rt, pd2, strlen(pd2), 200);
  verdict("a leave with no metas still names who left", nPresence == 3 && !strcmp(lastLeaves, "{\"m3\":{}}"));
  int calls = nBroadcast + nPresence;
  rt_text(rt, "not json", 8, 200);
  rt_text(rt, "[1,2]", 5, 200);
  rt_text(rt, "{\"topic\":\"realtime:other\",\"event\":\"broadcast\",\"payload\":{\"event\":\"x\",\"payload\":{}}}", 76,
          200);
  rt_text(rt, "{\"event\":\"broadcast\"}", 21, 200);
  verdict("garbage, other topics and frames with no topic are ignored",
          nBroadcast + nPresence == calls && rt_state(rt) == RT_SUBSCRIBED);

  /* ---- heartbeat and token ---- */
  rt_tick(rt, 14000);
  verdict("no heartbeat before 15 s after the open", count_frames("heartbeat") == 0);
  rt_tick(rt, 15100);
  f = last_frame();
  verdict("the heartbeat: topic phoenix, empty payload, a ref", !strcmp(s(f, "topic"), "phoenix") &&
                                                                    !strcmp(s(f, "event"), "heartbeat") &&
                                                                    s(f, "ref")[0] && !has_frame("access_token"));
  char hbRef[24];
  snprintf(hbRef, sizeof hbRef, "%s", s(f, "ref"));
  cJSON_Delete(f);
  server(
      rt,
      "{\"topic\":\"phoenix\",\"event\":\"phx_reply\",\"payload\":{\"status\":\"ok\",\"response\":{}},\"ref\":\"%s\"}",
      hbRef, "", 15200);
  snprintf(token, sizeof token, "tok-2");
  rt_tick(rt, 30200);
  f = last_frame();
  verdict("a renewed token is told to the channel with the next heartbeat",
          count_frames("heartbeat") == 2 && !strcmp(s(f, "event"), "access_token") &&
              !strcmp(s(cJSON_GetObjectItem(f, "payload"), "access_token"), "tok-2") &&
              !strcmp(s(f, "join_ref"), joinRef));
  cJSON_Delete(f);
  verdict("an answered heartbeat keeps the socket", nClose == 0 && nConnect == 1);
  last_heartbeat_ref(hbRef);
  server(
      rt,
      "{\"topic\":\"phoenix\",\"event\":\"phx_reply\",\"payload\":{\"status\":\"ok\",\"response\":{}},\"ref\":\"%s\"}",
      hbRef, "", 30250);
  rt_tick(rt, 45300);
  verdict("the same token is not sent again", count_frames("access_token") == 1 && count_frames("heartbeat") == 3);
  /* the third was never answered */
  rt_tick(rt, 60400);
  verdict("a heartbeat never answered: the socket is dropped, the channel is no longer joined",
          nClose == 1 && rt_state(rt) == RT_WAIT && lastStatus == 0);
  rt_tick(rt, 62000);
  verdict("... and nothing is tried for 3 s", nConnect == 1);
  rt_tick(rt, 63500);
  verdict("... then a new socket is asked for", nConnect == 2 && rt_state(rt) == RT_CONNECTING);
  rt_closed(rt, 64000);
  verdict("the new socket failing: the wait doubles", rt_state(rt) == RT_WAIT);
  rt_tick(rt, 69900);
  verdict("... 6 s", nConnect == 2);
  rt_tick(rt, 70100);
  verdict("... then again", nConnect == 3);
  rt_opened(rt, 70200);
  verdict("a late close of a socket we dropped is not taken for the new one", rt_state(rt) == RT_JOINING);
  cJSON *j2 = last_frame();
  char join2[24];
  snprintf(join2, sizeof join2, "%s", s(j2, "ref"));
  verdict("a new join with a new ref and the latest token",
          strcmp(join2, joinRef) && !strcmp(s(cJSON_GetObjectItem(j2, "payload"), "access_token"), "tok-2"));
  cJSON_Delete(j2);
  server(
      rt,
      "{\"topic\":\"realtime:watch-party:p1\",\"event\":\"phx_reply\",\"payload\":{\"status\":\"ok\"},\"ref\":\"%s\"}",
      "999", "", 70300);
  verdict("a reply to some other ref is not the join's", rt_state(rt) == RT_JOINING);
  server(
      rt,
      "{\"topic\":\"realtime:watch-party:p1\",\"event\":\"phx_reply\",\"payload\":{\"status\":\"ok\"},\"ref\":\"%s\"}",
      join2, "", 70400);
  verdict("the right one joins", rt_state(rt) == RT_SUBSCRIBED && lastStatus == 1);

  /* ---- the channel closed by the server ---- */
  int connects = nConnect, joins = count_frames("phx_join");
  server(
      rt,
      "{\"topic\":\"realtime:watch-party:p1\",\"event\":\"phx_error\",\"payload\":{},\"ref\":\"%s\",\"join_ref\":\"%s\"}",
      join2, "old-join", 71000);
  verdict("an error of an earlier join is not ours", rt_state(rt) == RT_SUBSCRIBED);
  server(
      rt,
      "{\"topic\":\"realtime:watch-party:p1\",\"event\":\"phx_error\",\"payload\":{},\"ref\":\"%s\",\"join_ref\":\"%s\"}",
      join2, join2, 71000);
  verdict("an error of ours: not joined, the wait starts", rt_state(rt) == RT_WAIT && lastStatus == 0);
  rt_tick(rt, 73900);
  verdict("... 3 s with the socket kept", count_frames("phx_join") == joins);
  rt_tick(rt, 74100);
  verdict("... then it joins again on the same socket",
          count_frames("phx_join") == joins + 1 && nConnect == connects && rt_state(rt) == RT_JOINING);
  cJSON *j3 = last_frame();
  char join3[24];
  snprintf(join3, sizeof join3, "%s", s(j3, "ref"));
  cJSON_Delete(j3);
  server(
      rt,
      "{\"topic\":\"realtime:watch-party:p1\",\"event\":\"phx_reply\",\"payload\":{\"status\":\"error\",\"response\":{\"reason\":\"unauthorized\"}},\"ref\":\"%s\"}",
      join3, "", 74200);
  verdict("a refused join is tried again after a wait", rt_state(rt) == RT_WAIT && lastStatus == 0);
  rt_tick(rt, 80000);
  verdict("... the wait is 6 s the second time", rt_state(rt) == RT_WAIT);
  rt_tick(rt, 80300);
  verdict("... then it joins", rt_state(rt) == RT_JOINING && count_frames("phx_join") == joins + 2);
  const char *sys =
      "{\"topic\":\"realtime:watch-party:p1\",\"event\":\"system\",\"payload\":{\"message\":\"Subscribed to PostgreSQL\",\"status\":\"ok\",\"extension\":\"postgres_changes\",\"channel\":\"watch-party:p1\"},\"ref\":null}";
  rt_text(rt, sys, strlen(sys), 80100);
  verdict("a system ok while joining also means joined", rt_state(rt) == RT_SUBSCRIBED && lastStatus == 1);
  rt_tick(rt, 80200);
  verdict("a join that is answered keeps the heartbeat running", nClose == 1);

  /* ---- a join nobody answers ---- */
  rt_stop(rt);
  verdict("stop: a leave, the socket dropped, nothing reconnects",
          has_frame("phx_leave") && nClose == 2 && rt_state(rt) == RT_IDLE && lastStatus == 0);
  int c0 = nConnect;
  rt_tick(rt, 200000);
  rt_closed(rt, 200100);
  verdict("(ticks and a late close after stop do nothing)", nConnect == c0 && rt_state(rt) == RT_IDLE);
  reset_world();
  rt_open(rt, "watch-party:p2", "m9", 300000);
  rt_opened(rt, 300050);
  rt_tick(rt, 309000);
  verdict("a join waiting under 10 s is waited for", nClose == 0 && rt_state(rt) == RT_JOINING);
  rt_tick(rt, 310100);
  verdict("a join nobody answers in 10 s: the socket is dead", nClose == 1 && rt_state(rt) == RT_WAIT);

  /* ---- sending fails, token missing ---- */
  reset_world();
  rt_stop(rt);
  token[0] = 0;
  rt_open(rt, "watch-party:p3", "m", 400000);
  rt_opened(rt, 400001);
  cJSON *j4 = last_frame();
  verdict("no token: the join goes without access_token",
          j4 && !cJSON_GetObjectItem(cJSON_GetObjectItem(j4, "payload"), "access_token"));
  cJSON_Delete(j4);
  rt_stop(rt);
  reset_world();
  sendOk = 0;
  rt_open(rt, "watch-party:p4", "m", 500000);
  rt_opened(rt, 500001);
  verdict("a socket that cannot be written is dropped", nClose == 1 && rt_state(rt) == RT_WAIT);
  rt_free(rt);
  reset_world();
  printf(fails ? "%d FAILED\n" : "ALL OK\n", fails);
  return fails != 0;
}

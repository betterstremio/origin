/* core/wsconn.c, core/wsframe.c and core/realtime.c together over a real socket: net.c's connect-only libcurl
   connection to tests/realtime/server.py (plain ws:// on 127.0.0.1): the Upgrade, masked frames read by another
   implementation, big and fragmented messages, ping, the token renewed with a heartbeat, a close from the server, a cut
   socket, the reconnect and the leave. TLS is libcurl's own (wss:// is the same bytes over it): this test does not
   cover it. Run by tests/realtime/run.sh (it builds this with RT_HEARTBEAT_MS=400 and RT_RETRY_MS=300). */
#include "../../src/core/net.c"
#include "core/wsconn.h"
#include "core/realtime.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

unsigned SDL_GetTicks(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (unsigned)(t.tv_sec * 1000 + t.tv_nsec / 1000000);
}
const char *plat_device_name(void) {
  return "test";
}
int plat_mem_total_mb(void) {
  return 2048;
}
void plat_thread_background(int level) {
  (void)level;
}
const char *update_current(void) {
  return "0";
}
int plat_random(void *buf, int n) {
  FILE *f = fopen("/dev/urandom", "rb");
  int got = f ? (int)fread(buf, 1, (size_t)n, f) : 0;
  if (f)
    fclose(f);
  return got == n;
}

static int fails;
static void verdict(const char *what, int ok) {
  printf("  %-62s %s\n", what, ok ? "ok" : "FAIL");
  fflush(stdout);
  if (!ok)
    fails++;
}
static long long now_ms(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static Realtime *rt;
static char url[256];
static char token[32] = "tok-test";
static int subscribed, nStatus;
static char *presenceJoins;
static char lastEvent[32];
static char *lastBody;
static size_t lastBodyLen;
static int nBroadcast;

static void h_connect(void *ud) {
  (void)ud;
  wsconn_connect(url);
}
static int h_send(void *ud, const char *t) {
  (void)ud;
  return wsconn_send(t);
}
static void h_close(void *ud) {
  (void)ud;
  wsconn_close();
}
static int h_token(void *ud, char *out, size_t cap) {
  (void)ud;
  snprintf(out, cap, "%s", token);
  return 1;
}
static void h_status(void *ud, int s) {
  (void)ud;
  subscribed = s;
  nStatus++;
}
static void h_broadcast(void *ud, const char *ev, const cJSON *p) {
  (void)ud;
  snprintf(lastEvent, sizeof lastEvent, "%s", ev);
  free(lastBody);
  lastBody = cJSON_PrintUnformatted(p);
  lastBodyLen = lastBody ? strlen(lastBody) : 0;
  nBroadcast++;
}
static void h_presence(void *ud, const cJSON *j, const cJSON *l) {
  (void)ud;
  (void)l;
  char *t = cJSON_PrintUnformatted(j);
  if (t && strcmp(t, "{}")) {
    free(presenceJoins);
    presenceJoins = t;
  } else
    free(t);
}
/* what the party module does with the socket's events */
static void on_ev(int ev, const char *text, size_t n, void *ud) {
  (void)ud;
  if (ev == WSC_OPEN)
    rt_opened(rt, now_ms());
  else if (ev == WSC_TEXT)
    rt_text(rt, text, n, now_ms());
  else if (ev == WSC_CLOSED)
    rt_closed(rt, now_ms());
}
static void spin(int ms) {
  long long end = now_ms() + ms;
  while (now_ms() < end) {
    wsconn_poll(on_ev, NULL);
    rt_tick(rt, now_ms());
    struct timespec ts = { 0, 5000000 };
    nanosleep(&ts, NULL);
  }
}
#define WAIT(cond, ms)                 \
  ({                                   \
    long long end_ = now_ms() + (ms);  \
    while (!(cond) && now_ms() < end_) \
      spin(10);                        \
    (cond) ? 1 : 0;                    \
  })

static int sent_wait(const char *event, const char *json, int ms) {
  cJSON *p = cJSON_Parse(json);
  nBroadcast = 0;
  int ok = rt_broadcast(rt, event, p);
  cJSON_Delete(p);
  return ok && WAIT(nBroadcast > 0, ms);
}

int main(int argc, char **argv) {
  if (argc < 2)
    return 2;
  snprintf(url, sizeof url, "ws://127.0.0.1:%s/realtime/v1/websocket?apikey=testkey&vsn=1.0.0", argv[1]);
  verdict("libcurl is loaded and can send and receive",
          net_init(NULL) == 1 && net_ws_supported() && wsconn_supported());
  RtHooks h = { h_connect, h_send, h_close, h_token, h_status, h_broadcast, h_presence, NULL };
  rt = rt_new(&h);
  rt_open(rt, "watch-party:p1", "m1", now_ms());
  verdict("connects, upgrades, joins the channel", WAIT(subscribed, 4000));
  verdict("presence_state arrives: the other member",
          WAIT(presenceJoins != NULL, 2000) && strstr(presenceJoins, "\"m2\"") && strstr(presenceJoins, "\"ready\"") &&
              !strstr(presenceJoins, "phx_ref"));
  verdict(
      "a broadcast is echoed back whole (UTF-8 too)",
      sent_wait("state", "{\"seq\":7,\"paused\":false,\"member_id\":\"m1\",\"t\":\"h\xc3\xa9llo \xe2\x9c\x93\"}",
                2000) &&
          !strcmp(lastEvent, "echo") &&
          !strcmp(
              lastBody,
              "{\"got\":{\"seq\":7,\"paused\":false,\"member_id\":\"m1\",\"t\":\"h\xc3\xa9llo \xe2\x9c\x93\"},\"as\":\"state\"}"));
  verdict("a track goes through", rt_track(rt, NULL) == 1);
  char *bigJson = malloc(70100);
  strcpy(bigJson, "{\"x\":\"");
  size_t pre = strlen(bigJson);
  memset(bigJson + pre, 'q', 70000);
  strcpy(bigJson + pre + 70000, "\"}");
  int bigOk = sent_wait("big", bigJson, 3000);
  verdict("70000 bytes out (64-bit length) and 70000 back", bigOk && lastBodyLen > 70000);
  free(bigJson);
  verdict("the server's ping is answered (the server logs the pong)", sent_wait("cmd", "{\"do\":\"ping\"}", 100) == 0);
  spin(200);
  nBroadcast = 0;
  cJSON *frag = cJSON_Parse("{\"do\":\"frag\"}");
  rt_broadcast(rt, "cmd", frag);
  cJSON_Delete(frag);
  verdict("a 40000-byte message in three frames with a ping inside",
          WAIT(nBroadcast > 0, 2000) && !strcmp(lastEvent, "big") && lastBodyLen > 40000);
  snprintf(token, sizeof token, "tok-test2");
  int calls = nStatus;
  spin(1100);
  verdict("(heartbeats ran, the socket stayed)", subscribed && nStatus == calls);
  int before = nStatus;
  cJSON *cmd = cJSON_Parse("{\"do\":\"close\"}");
  rt_broadcast(rt, "cmd", cmd);
  cJSON_Delete(cmd);
  verdict("a close from the server: not joined", WAIT(!subscribed, 2000));
  verdict("... then it connects again and joins", WAIT(subscribed, 4000) && nStatus >= before + 2);
  cmd = cJSON_Parse("{\"do\":\"drop\"}");
  rt_broadcast(rt, "cmd", cmd);
  cJSON_Delete(cmd);
  verdict("a socket cut: not joined", WAIT(!subscribed, 2000));
  verdict("... and joined again, on a third connection", WAIT(subscribed, 5000));
  verdict("still sends after the reconnects", sent_wait("state", "{\"seq\":9}", 2000) && !strcmp(lastEvent, "echo"));
  rt_stop(rt);
  spin(300);
  verdict("stop: not joined, no reconnect", !subscribed && rt_state(rt) == RT_IDLE);
  struct timespec ts = { 0, 600000000 };
  nanosleep(&ts, NULL);
  verdict("a stopped channel stays stopped", rt_state(rt) == RT_IDLE && !subscribed);
  rt_free(rt);
  printf(fails ? "%d FAILED\n" : "ALL OK\n", fails);
  return fails != 0;
}

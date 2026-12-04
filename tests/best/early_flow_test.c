/* Exercise the real autoplay callbacks with a controlled clock and speed measurement. */
#include "../../src/core/best.c"
#include <assert.h>

static double now;
static char speed[32];
static int calls;
static unsigned frame;

double app_now(void) {
  return now;
}
unsigned app_frame(void) {
  return frame;
}
static void tick(void) {
  frame++;
  best_tick();
}
const char *T(const char *en) {
  return en;
}
const char *T1(const char *en, const char *k, const char *v) {
  (void)k;
  (void)v;
  return en;
}
const char *store_get(const char *key, const char *fallback) {
  return strcmp(key, "netMbps") ? fallback : speed;
}
void store_set(const char *key, const char *value) {
  if (!strcmp(key, "netMbps"))
    snprintf(speed, sizeof speed, "%s", value);
}
cJSON *store_node(const char *key) {
  (void)key;
  return NULL;
}
int store_set_node(const char *key, cJSON *value) {
  (void)key;
  cJSON_Delete(value);
  return 1;
}
void sb_stream_info(const Stream *s, char *out, size_t cap) {
  snprintf(out, cap, "%s %s", s->name, s->title);
}
int sb_stream_is_limit(const Stream *s) {
  (void)s;
  return 0;
}
int p2p_available(void) {
  return 0;
}
static void picked(const Stream *s, const BestRate *r, void *ud) {
  (void)ud;
  assert(s && r && r->s == s);
  calls++;
}
static void start(const char *mbps) {
  flow_end();
  memset(&F, 0, sizeof F);
  snprintf(speed, sizeof speed, "%s", mbps);
  now = calls = 0;
  caps = (TvCaps){ .maxRes = 1080 };
  capsKnown = capsTrusted = 1;
  F.on = 1;
  F.tok = 1;
  F.dur = 100;
  F.durKnown = 1;
  F.cb = picked;
}
static void offer(void) {
  StreamGroup g = { 0 };
  g.items = calloc(1, sizeof *g.items);
  assert(g.items);
  g.n = 1;
  snprintf(g.items->url, sizeof g.items->url, "https://example.test/stream");
  snprintf(g.items->title, sizeof g.items->title, "Movie 1080p WEB-DL 4 GB");
  on_part(&g, 0, (void *)(uintptr_t)1);
}
int main(void) {
  start("0");
  offer();
  now = 2;
  tick();
  assert(calls == 0 && F.tGrace);
  mail.speedReady = mail.speedOk = 1;
  mail.mbps = 100;
  tick();
  assert(calls == 1 && !F.on);
  offer();
  on_ans(0, 2, 0, (void *)(uintptr_t)1);
  on_done(2, (void *)(uintptr_t)1);
  assert(calls == 1 && !F.on && F.n == 0);

  start("100");
  offer();
  assert(calls == 0);
  now = 0.5;
  on_done(1, (void *)(uintptr_t)1);
  assert(calls == 1 && !F.on);

  start("100");
  F.durKnown = 0;
  offer();
  now = 2;
  tick();
  assert(calls == 0 && F.on);
  on_done(1, (void *)(uintptr_t)1);
  assert(calls == 1 && !F.on);
  puts("early autoplay flow passed");
}

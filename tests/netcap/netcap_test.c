/* An answer kept in memory stops at a limit (net.c, NET_BODY_MAX): a body a few MB long comes whole, one of 40 MB (or
   a few KB of gzip that unpacks to it) fails the transfer, however it is fetched; a request that names a smaller limit
   keeps it. And answers that land together cost one frame at most a little past PUMP_MS. Against
   tests/netcap/server.py. Run by tests/netcap/run.sh. */
#include "../../src/core/net.c"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
/* what net.c takes from the rest of the app */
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
static int fails;
static void verdict(const char *what, int ok) {
  printf("  %-52s %s\n", what, ok ? "ok" : "FAIL");
  if (!ok)
    fails++;
}
static int async_status = -2;
static size_t async_len;
static void on_async(int st, const unsigned char *b, size_t n, void *ud) {
  (void)b;
  (void)ud;
  async_status = st;
  async_len = n;
}
static int wait_async(void) {
  for (int i = 0; i < 10000 && async_status == -2; i++) {
    net_pump();
    struct timespec ts = { 0, 2000000 };
    nanosleep(&ts, NULL);
  }
  return async_status;
}
static size_t sync_len(const char *url, int *st) {
  size_t len = 0;
  unsigned char *b = net_fetch_sync(url, &len, st, 10000);
  size_t got = b ? len : 0;
  free(b);
  return got;
}
static void check_capacity(void) {
  Req r = { .maxBody = 1024 };
  char chunk[1024] = { 0 };
  verdict("near-limit body leaves only one byte for the NUL", on_data(chunk, 1, sizeof chunk, &r) == sizeof chunk &&
                                                                  r.cap == sizeof chunk + 1 && r.len == sizeof chunk &&
                                                                  r.body[r.len] == 0);
  verdict("growth past the limit does not change capacity", on_data(chunk, 1, 1, &r) == 0 && r.cap == sizeof chunk + 1);
  verdict("overflowing callback length is rejected", on_data(chunk, SIZE_MAX, 2, &r) == 0);
  free(r.body);
  /* growth by small chunks: the capacity never goes over limit + NUL, and the doubling still happens below it */
  Req g = { .maxBody = 1000 };
  size_t top = 0;
  int ok = 1, grew = 0;
  for (int i = 0; i < 100; i++) {
    size_t before = g.cap;
    ok &= on_data(chunk, 1, 10, &g) == 10;
    if (g.cap > top)
      top = g.cap;
    if (before && g.cap > before && g.cap < 1001)
      grew = 1;
  }
  verdict("chunked growth up to the limit stays within limit + 1", ok && g.len == 1000 && top <= 1001 && grew);
  verdict("one byte more than the limit fails", on_data(chunk, 1, 1, &g) == 0 && g.cap <= 1001);
  free(g.body);
  Req e = { .maxBody = 1000, .keepStart = 1 };
  on_data(chunk, 1, 1000, &e);
  verdict("a start that ends exactly on the limit is kept", !e.cut && on_data(chunk, 1, 500, &e) == 0 && e.cut &&
                                                                e.len == 1000);
  free(e.body);
  Req m = { .maxBody = SIZE_MAX };
  verdict("a limit of SIZE_MAX does not overflow the capacity", on_data(chunk, 1, 10, &m) == 10 && m.cap == 22);
  free(m.body);
}

/* answers that land together are handed out over several frames when they cost more than PUMP_MS, in order */
static int pumpSeen[64], pumpN;
static void on_pumped(int st, const unsigned char *b, size_t n, void *ud) {
  (void)b;
  (void)n;
  if (st == 200)
    pumpSeen[pumpN++] = (int)(intptr_t)ud;
  if ((intptr_t)ud >= 100) { /* a slow one: longer than a frame's share */
    struct timespec ts = { 0, (PUMP_MS + 4) * 1000000L };
    nanosleep(&ts, NULL);
  }
}
static void finished_add(intptr_t tag) {
  Req *r = req_new();
  r->cb = on_pumped;
  r->ud = (void *)tag;
  r->status = 200;
  pthread_mutex_lock(&mu);
  npending++;
  finish_req(r);
  pthread_mutex_unlock(&mu);
}
static void check_pump_budget(void) {
  pumpN = 0;
  for (int i = 0; i < 40; i++)
    finished_add(i);
  net_pump();
  verdict("quick answers all come in one frame", pumpN == 40 && net_pending() == 0);
  pumpN = 0;
  for (int i = 0; i < 3; i++)
    finished_add(100 + i);
  net_pump();
  int first = pumpN;
  net_pump();
  net_pump();
  verdict("slow answers come one a frame, in order", first == 1 && pumpN == 3 && pumpSeen[0] == 100 &&
                                                         pumpSeen[1] == 101 && pumpSeen[2] == 102 &&
                                                         net_pending() == 0);
}
int main(int argc, char **argv) {
  check_capacity();
  check_pump_budget();
  int port = argc > 1 ? atoi(argv[1]) : 8083;
  char u[160];
  if (!net_init(NULL)) {
    printf("net_init failed\n");
    return 1;
  }
  char path[] = "/tmp/origin-netcap-XXXXXX";
  int fd = mkstemp(path);
  if (fd < 0 || ftruncate(fd, NET_BODY_MAX + 1) || close(fd))
    return 1;
  net_file(path, on_async, NULL);
  verdict("oversized disk response is a cache miss", wait_async() == 404 && async_len == 0);
  FILE *file = fopen(path, "wb");
  if (!file || fputs("{}", file) == EOF || fclose(file))
    return 1;
  async_status = -2;
  net_file(path, on_async, NULL);
  verdict("next disk response comes whole", wait_async() == 200 && async_len == 2);
  remove(path);
  int st = 0;
  snprintf(u, sizeof u, "http://127.0.0.1:%d/small", port);
  verdict("1 MB comes whole (sync)", sync_len(u, &st) == (1u << 20) && st == 200);
  async_status = -2;
  net_get(u, on_async, NULL);
  verdict("1 MB comes whole (queue)", wait_async() == 200 && async_len == (1u << 20));
  snprintf(u, sizeof u, "http://127.0.0.1:%d/big", port);
  verdict("40 MB fails (sync)", sync_len(u, &st) == 0 && st != 200);
  async_status = -2;
  net_get(u, on_async, NULL);
  verdict("40 MB fails (queue)", wait_async() == 0);
  snprintf(u, sizeof u, "http://127.0.0.1:%d/bomb", port);
  verdict("gzip that unpacks to 40 MB fails (sync)", sync_len(u, &st) == 0 && st != 200);
  async_status = -2;
  net_get(u, on_async, NULL);
  verdict("gzip that unpacks to 40 MB fails (queue)", wait_async() == 0);
  snprintf(u, sizeof u, "http://127.0.0.1:%d/small", port);
  async_status = -2;
  net_get_bg_max(u, 10000, 1000, on_async, NULL);
  verdict("a smaller limit by the caller is kept", wait_async() == 0);
  async_status = -2;
  net_get_bg_start(u, 10000, 1000, on_async, NULL);
  verdict("... or its start is kept, with the status", wait_async() == 200 && async_len == 1000);
  snprintf(u, sizeof u, "http://127.0.0.1:%d/big", port);
  async_status = -2;
  net_get_bg_start(u, 10000, 1u << 20, on_async, NULL);
  verdict("the start of 40 MB, the rest not read", wait_async() == 200 && async_len == (1u << 20));
  snprintf(u, sizeof u, "http://127.0.0.1:%d/small", port);
  snprintf(u, sizeof u, "http://127.0.0.1:%d/ok", port);
  verdict("the next request is not hurt", sync_len(u, &st) == 2 && st == 200);
  printf(fails ? "netcap: %d FAILED\n" : "netcap: all passed\n", fails);
  return fails != 0;
}

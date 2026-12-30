/* tests/ahead: addon answers asked for ahead (src/core/ahead.c), over a made-up network and clock */
#include <time.h>
static double now = 100;
static int test_clock(struct timespec *t) {
  t->tv_sec = (time_t)now;
  t->tv_nsec = 0;
  return 0;
}
#define clock_gettime(id, t) test_clock(t)
#include "../../src/core/ahead.c"

/* the network: requests wait here until the test answers them */
typedef struct {
  char url[64];
  NetCb cb;
  void *ud;
  int bg, live;
} Req;
static Req reqs[64];
static int nreq, full, files;
static unsigned add(const char *url, NetCb cb, void *ud, int bg) {
  if (full)
    return 0;
  Req *r = &reqs[nreq++];
  snprintf(r->url, sizeof r->url, "%s", url);
  r->cb = cb;
  r->ud = ud;
  r->bg = bg;
  r->live = 1;
  return (unsigned)nreq;
}
unsigned net_get_bg(const char *url, int timeoutMs, NetCb cb, void *ud) {
  return add(url, cb, ud, 1);
}
unsigned net_get_timeout(const char *url, int timeoutMs, NetCb cb, void *ud) {
  return add(url, cb, ud, 0);
}
unsigned net_file(const char *path, NetCb cb, void *ud) {
  files++;
  return add("file", cb, ud, 0);
}
static void answer(int i, int st, const char *body) {
  Req *r = &reqs[i];
  if (!r->live)
    return;
  r->live = 0;
  r->cb(st, (const unsigned char *)body, body ? strlen(body) : 0, r->ud);
}
void net_cancel(unsigned id) {
  if (reqs[id - 1].live)
    reqs[id - 1].live = 2; /* (told on a later frame) */
}

static int fails, calls, gotSt;
static char got[64];
static void cb(int st, const unsigned char *b, size_t n, void *ud) {
  calls++;
  gotSt = st;
  snprintf(got, sizeof got, "%.*s", (int)n, b ? (const char *)b : "");
  if (ud != &fails)
    fails++, printf("FAIL: another caller's data\n");
}
static void fresh(void) {
  ahead_clear();
  for (int i = 0; i < nreq; i++)
    if (reqs[i].live)
      answer(i, -1, NULL);
  nreq = files = calls = gotSt = full = 0;
  got[0] = 0;
}
#define CHECK(c)                                  \
  do {                                            \
    if (!(c)) {                                   \
      printf("FAIL line %d: %s\n", __LINE__, #c); \
      fails++;                                    \
    }                                             \
  } while (0)

int main(void) {
  /* asked ahead and answered: the lookup gets it on a later frame, once, without a request */
  ahead_ask("a", 1);
  ahead_ask("a", 1);
  CHECK(nreq == 1 && reqs[0].bg);
  answer(0, 200, "list");
  CHECK(held == 4 && ahead_get("a", 1, cb, &fails) && !calls && nreq == 2 && files == 1);
  answer(1, 404, NULL);
  CHECK(calls == 1 && gotSt == 200 && !strcmp(got, "list") && !held && !list);
  CHECK(ahead_get("a", 1, cb, &fails) && nreq == 3 && !reqs[2].bg && files == 1);
  fresh();

  /* still on its way: it is waited for; what was never asked ahead is asked now */
  ahead_ask("a", 1);
  CHECK(ahead_get("a", 1, cb, &fails) && ahead_get("b", 1, cb, &fails) && nreq == 2 && !calls);
  ahead_clear(); /* (it does not take it from who waits) */
  answer(0, 200, "late");
  CHECK(calls == 1 && !strcmp(got, "late"));
  fresh();

  /* a second lookup for the same: a request of its own */
  ahead_ask("a", 1);
  ahead_get("a", 1, cb, &fails);
  ahead_get("a", 1, cb, &fails);
  CHECK(nreq == 2 && !reqs[1].bg);
  fresh();

  /* failed ahead: nothing kept; with somebody waiting, asked once more, and that answer counts */
  ahead_ask("a", 1);
  answer(0, 503, "no");
  CHECK(!list && !held);
  ahead_ask("b", 1);
  ahead_get("b", 1, cb, &fails);
  answer(1, 0, NULL);
  CHECK(!calls && nreq == 3 && !strcmp(reqs[2].url, "b"));
  answer(2, 503, NULL);
  CHECK(calls == 1 && gotSt == 503);
  fresh();

  /* 404 is an answer: nothing for this video */
  ahead_ask("a", 1);
  answer(0, 404, "");
  ahead_get("a", 1, cb, &fails);
  answer(1, 404, NULL);
  CHECK(calls == 1 && gotSt == 404 && files == 1);
  fresh();

  /* too old: asked again */
  ahead_ask("a", 1);
  answer(0, 200, "old");
  now += AHEAD_KEEP_S + 5;
  CHECK(ahead_get("a", 1, cb, &fails) && !files && nreq == 2 && !held && !list);
  fresh();

  /* no more than the limit in memory */
  char *big = malloc(AHEAD_MAX_BYTES);
  memset(big, 'x', AHEAD_MAX_BYTES - 1);
  big[AHEAD_MAX_BYTES - 1] = 0;
  ahead_ask("a", 1);
  ahead_ask("b", 1);
  answer(0, 200, big);
  answer(1, 200, "small");
  CHECK(held == AHEAD_MAX_BYTES - 1 && list && !list->next);
  free(big);
  fresh();
  CHECK(!held && !list);

  /* put away while out: its late answer is not kept */
  ahead_ask("a", 1);
  ahead_clear();
  answer(0, 200, "late");
  CHECK(!list && !held);
  fresh();

  /* no record for a request: 0, and nobody is called */
  full = 1;
  ahead_ask("a", 1);
  CHECK(!list && !ahead_get("a", 1, cb, &fails) && !calls);
  fresh();
  ahead_ask("a", 1);
  answer(0, 200, "x");
  full = 1;
  CHECK(!ahead_get("a", 1, cb, &fails) && !calls && !held && !list);
  fresh();

  printf(fails ? "%d failed\n" : "ahead: all passed\n", fails);
  return fails != 0;
}

/* Addon answers asked for ahead: see ahead.h */
#include "core/ahead.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct Ahead Ahead;
struct Ahead {
  Ahead *next;
  char *url;
  unsigned id; /* the request on its way, 0 once answered */
  int status, listed; /* listed: still in the list (else it is only kept for who waits) */
  unsigned char *body;
  size_t len;
  double at;
  NetCb cb; /* the lookup waiting for it, if any */
  void *ud;
  int timeoutMs;
};
static Ahead *list;
static size_t held;

static double clock_s(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + t.tv_nsec / 1e9;
}
static void unlist(Ahead *a) {
  if (!a->listed)
    return;
  Ahead **p = &list;
  while (*p != a)
    p = &(*p)->next;
  *p = a->next;
  a->listed = 0;
  held -= a->len;
}
static void drop(Ahead *a) {
  unlist(a);
  free(a->url);
  free(a->body);
  free(a);
}
static void on_answer(int st, const unsigned char *b, size_t n, void *ud) {
  Ahead *a = ud;
  a->id = 0;
  int good = st == 200 || st == 404; /* (404 is an answer: an addon with nothing for this video) */
  if (a->cb) {
    NetCb cb = a->cb;
    void *cu = a->ud;
    if (good || st == -1 ||
        !net_get_timeout(a->url, a->timeoutMs, cb, cu)) /* (failed ahead: asked once more, now it counts) */
      cb(st, b, n, cu);
    drop(a);
    return;
  }
  if (!good || !a->listed || n > AHEAD_MAX_BYTES - held || !(a->body = malloc(n + 1))) {
    drop(a);
    return;
  }
  if (n)
    memcpy(a->body, b, n);
  a->body[n] = 0;
  a->len = n;
  held += n;
  a->status = st;
  a->at = clock_s();
}
static void on_kept(int st, const unsigned char *b, size_t n, void *ud) {
  (void)b;
  (void)n;
  Ahead *a = ud;
  if (st == -1)
    a->cb(-1, NULL, 0, a->ud);
  else
    a->cb(a->status, a->body, a->len, a->ud);
  drop(a);
}
void ahead_ask(const char *url, int timeoutMs) {
  for (Ahead *a = list; a; a = a->next)
    if (!strcmp(a->url, url))
      return; /* (two entries of one addon) */
  Ahead *a = calloc(1, sizeof *a);
  size_t n = strlen(url) + 1;
  if (!a || !(a->url = malloc(n))) {
    free(a);
    return;
  }
  memcpy(a->url, url, n);
  a->listed = 1;
  a->next = list;
  list = a;
  a->id = net_get_bg(url, timeoutMs, on_answer, a);
  if (!a->id)
    drop(a);
}
unsigned ahead_get(const char *url, int timeoutMs, NetCb cb, void *ud) {
  Ahead *a = list;
  while (a && strcmp(a->url, url))
    a = a->next;
  if (!a)
    return net_get_timeout(url, timeoutMs, cb, ud);
  unlist(a);
  a->cb = cb;
  a->ud = ud;
  a->timeoutMs = timeoutMs;
  if (a->id)
    return a->id;
  unsigned id = clock_s() - a->at <= AHEAD_KEEP_S ? net_file("", on_kept, a) : 0; /* (no such file: the next frame) */
  if (!id) {
    drop(a);
    id = net_get_timeout(url, timeoutMs, cb, ud);
  }
  return id;
}
void ahead_clear(void) {
  while (list) {
    Ahead *a = list;
    unsigned id = a->id;
    if (id) {
      unlist(a); /* its answer drops it */
      net_cancel(id);
    } else
      drop(a);
  }
}

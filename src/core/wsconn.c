/* One WebSocket connection (wsconn.h). */
#include "core/wsconn.h"
#include "core/wsframe.h"
#include "core/net.h"
#include "platform/plat.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define MAX_MESSAGE ((size_t)512 << 10)
#define MAX_OUT 64 /* frames waiting to be sent */
#define READ_SLICE_MS 50 /* how long a read waits: also how long a send queued from the main thread can wait */
#define OPEN_MS 8000
#define UPGRADE_MS 10000

typedef struct Out {
  char *text;
  struct Out *next;
} Out;
typedef struct Link {
  unsigned gen;
  char url[1024];
  int stop; /* under mu */
  Out *out, *outTail; /* under mu */
  int nout;
} Link;
typedef struct Ev {
  unsigned gen;
  int ev;
  char *text;
  size_t n;
  struct Ev *next;
} Ev;

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static Link *cur; /* the connection the main thread means (under mu) */
static int curOpen; /* its Upgrade was answered (under mu) */
static unsigned nextGen = 1;
static unsigned liveGen; /* the events of this connection are wanted (0: none) */
static Ev *evHead, *evTail;

int wsconn_supported(void) {
  return net_ws_supported();
}

static void push_event(unsigned gen, int ev, const char *text, size_t n) {
  Ev *e = calloc(1, sizeof *e);
  if (!e)
    return;
  e->gen = gen;
  e->ev = ev;
  if (text) {
    e->text = malloc(n + 1);
    if (!e->text) {
      free(e);
      return;
    }
    memcpy(e->text, text, n);
    e->text[n] = 0;
    e->n = n;
  }
  pthread_mutex_lock(&mu);
  if (evTail)
    evTail->next = e;
  else
    evHead = e;
  evTail = e;
  pthread_mutex_unlock(&mu);
}
static int stopped(Link *l) {
  pthread_mutex_lock(&mu);
  int s = l->stop;
  pthread_mutex_unlock(&mu);
  return s;
}

/* ---- the connection's thread ---- */
typedef struct {
  NetWs *ws;
  Link *link;
  int closing; /* a close frame came or was sent */
  int failed;
} Conn;
static int send_frame(Conn *c, int op, const void *p, size_t n) {
  unsigned char mask[4], *buf = malloc(n + 14);
  if (!buf)
    return -1;
  if (!plat_random(mask, 4))
    for (int i = 0; i < 4; i++)
      mask[i] = (unsigned char)(rand() >> 3);
  size_t k = ws_encode(buf, n + 14, op, p, n, mask);
  int r = k ? net_ws_send(c->ws, buf, k, 5000) : -1;
  free(buf);
  return r;
}
static void on_msg(int op, const unsigned char *p, size_t n, void *ud) {
  Conn *c = ud;
  if (op == WS_TEXT) {
    push_event(c->link->gen, WSC_TEXT, (const char *)p, n);
  } else if (op == WS_PING) {
    if (send_frame(c, WS_PONG, p, n) < 0)
      c->failed = 1;
  } else if (op == WS_CLOSE) {
    if (!c->closing)
      send_frame(c, WS_CLOSE, p, n >= 2 ? 2 : 0); /* (the code back) */
    c->closing = 1;
  }
}
/* the queued texts, in order; -1 when the socket failed */
static int flush_out(Conn *c) {
  for (;;) {
    pthread_mutex_lock(&mu);
    Out *o = c->link->out;
    if (o) {
      c->link->out = o->next;
      if (!c->link->out)
        c->link->outTail = NULL;
      c->link->nout--;
    }
    pthread_mutex_unlock(&mu);
    if (!o)
      return 0;
    int r = send_frame(c, WS_TEXT, o->text, strlen(o->text));
    free(o->text);
    free(o);
    if (r < 0)
      return -1;
  }
}
static void free_link(Link *l) {
  pthread_mutex_lock(&mu);
  for (Out *o = l->out, *n; o; o = n) {
    n = o->next;
    free(o->text);
    free(o);
  }
  pthread_mutex_unlock(&mu);
  free(l);
}
static void *conn_thread(void *arg) {
  Link *l = arg;
  char hostport[300], base[320], path[700];
  int tls = 0;
  Conn c = { NULL, l, 0, 0 };
  WsReader rd;
  ws_reader_init(&rd, MAX_MESSAGE);
  if (!ws_url_parse(l->url, &tls, hostport, sizeof hostport, base, sizeof base, path, sizeof path))
    goto done;
  c.ws = net_ws_open(base, OPEN_MS);
  if (!c.ws || stopped(l))
    goto done;
  {
    unsigned char nonce[16];
    char key[32], req[1400], head[8192];
    if (!plat_random(nonce, 16))
      for (int i = 0; i < 16; i++)
        nonce[i] = (unsigned char)(rand() >> 3);
    size_t rn = ws_request(req, sizeof req, hostport, path, nonce, NULL, key);
    if (!rn || net_ws_send(c.ws, req, rn, 5000) < 0)
      goto done;
    size_t have = 0;
    int hl;
    for (int tries = 0;; tries++) {
      hl = ws_check_response(head, have, key);
      if (hl || have == sizeof head || tries > UPGRADE_MS / READ_SLICE_MS || stopped(l))
        break;
      int r = net_ws_recv(c.ws, head + have, sizeof head - have, READ_SLICE_MS);
      if (r < 0)
        goto done;
      have += (size_t)r;
    }
    if (hl <= 0)
      goto done;
    pthread_mutex_lock(&mu);
    if (!l->stop)
      curOpen = 1;
    pthread_mutex_unlock(&mu);
    push_event(l->gen, WSC_OPEN, NULL, 0);
    if ((size_t)hl < have && ws_feed(&rd, (unsigned char *)head + hl, have - (size_t)hl, on_msg, &c) < 0)
      goto done;
  }
  {
    unsigned char buf[16384];
    while (!stopped(l) && !c.closing && !c.failed) {
      if (flush_out(&c) < 0)
        break;
      int r = net_ws_recv(c.ws, buf, sizeof buf, READ_SLICE_MS);
      if (r < 0 || (r > 0 && ws_feed(&rd, buf, (size_t)r, on_msg, &c) < 0))
        break;
    }
  }
  if (stopped(l) && !c.closing && !c.failed) { /* asked to end: what was queued (a leave), then a close frame */
    flush_out(&c);
    send_frame(&c, WS_CLOSE, "\x03\xe8", 2);
  }
done:
  if (!stopped(l))
    push_event(l->gen, WSC_CLOSED, NULL, 0);
  net_ws_close(c.ws);
  ws_reader_free(&rd);
  pthread_mutex_lock(&mu);
  if (cur == l) {
    cur = NULL;
    curOpen = 0;
  }
  pthread_mutex_unlock(&mu);
  free_link(l);
  return NULL;
}

/* ---- the main thread's ---- */
void wsconn_close(void) {
  pthread_mutex_lock(&mu);
  if (cur) {
    cur->stop = 1; /* its thread ends it and frees it */
    cur = NULL;
    curOpen = 0;
  }
  nextGen++;
  liveGen = 0;
  for (Ev *e = evHead, *n; e; e = n) { /* what it had said is no longer wanted */
    n = e->next;
    free(e->text);
    free(e);
  }
  evHead = evTail = NULL;
  pthread_mutex_unlock(&mu);
}
int wsconn_connect(const char *url) {
  if (!url || strlen(url) >= sizeof(((Link *)0)->url) || !net_ws_supported())
    return 0;
  wsconn_close();
  Link *l = calloc(1, sizeof *l);
  if (!l)
    return 0;
  snprintf(l->url, sizeof l->url, "%s", url);
  pthread_mutex_lock(&mu);
  l->gen = liveGen = nextGen;
  cur = l;
  pthread_mutex_unlock(&mu);
  pthread_t t;
  if (pthread_create(&t, NULL, conn_thread, l)) {
    pthread_mutex_lock(&mu);
    cur = NULL;
    pthread_mutex_unlock(&mu);
    free(l);
    return 0;
  }
  pthread_detach(t);
  return 1;
}
int wsconn_send(const char *text) {
  Out *o = calloc(1, sizeof *o);
  if (!o)
    return 0;
  o->text = strdup(text);
  pthread_mutex_lock(&mu);
  Link *l = cur;
  int ok = l && curOpen && l->nout < MAX_OUT && o->text;
  if (ok) {
    if (l->outTail)
      l->outTail->next = o;
    else
      l->out = o;
    l->outTail = o;
    l->nout++;
  }
  pthread_mutex_unlock(&mu);
  if (!ok) {
    free(o->text);
    free(o);
  }
  return ok;
}
void wsconn_poll(WsConnCb cb, void *ud) {
  pthread_mutex_lock(&mu);
  Ev *list = evHead;
  evHead = evTail = NULL;
  pthread_mutex_unlock(&mu);
  for (Ev *e = list, *n; e; e = n) {
    n = e->next;
    pthread_mutex_lock(&mu);
    int live = e->gen == liveGen; /* (a callback may have closed the connection: what is left of it is dropped) */
    pthread_mutex_unlock(&mu);
    if (live)
      cb(e->ev, e->text ? e->text : "", e->n, ud);
    free(e->text);
    free(e);
  }
}

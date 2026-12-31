/* Cast receiver (cast.h). Everything happens in cast_tick on the main thread over non-blocking sockets: the
   discovery answer, the WebSocket handshake and frames, pairing, the commands and the state sent back. */
#include "core/cast.h"
#include "core/sockgone.h"
#include "core/wsframe.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdint.h>
#include <time.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>

#ifdef MSG_NOSIGNAL
#define SEND_FLAGS MSG_NOSIGNAL
#else
#define SEND_FLAGS 0
#endif
#define MAXC 4
#define INCAP 65536 /* the longest message of a phone that has not paired yet */
#define MSGCAP                                                                                             \
  (1024 * 1024) /* the longest of one that has, and what may wait to be sent to it: a film has hundreds of \
                   subtitles, each with its address */
#define KEEP_S 60 /* how long a play waits for what is against it */
#define MAXTOK 8

typedef struct {
  int fd, ws, auth;
  char *in;
  int inN, inCap;
  char *out;
  int outN, outCap;
  int lastS;
  double lastAt, heardAt, pingAt;
  char *msg;
  int msgN, msgCap, msgOp;
  unsigned trHash;
} Client; /* trHash: the tracks last told */ /* msg: a message arriving in fragments */
static CastHooks H;
static int udp = -1, lis = -1, on;
static double reopenAt; /* when the two ports are opened again (the system took them away); 0: they are well */
static Client C[MAXC];
static char tvId[40], mac[24], code[8];
static int codeFor = -1, wrong, lockouts; /* wrong: misses since the last lock or pairing; lockouts: locks in a row */
static double codeAt, lockUntil, lockAt;
/* a play that cannot start yet (H.wait says why): the last one, as it came, while its phone is there */
static struct {
  char *msg, title[256], why[160];
  int from; /* the phone's place in C */
  double at, seek; /* seek: a jump made meanwhile, -1 none */
} later;

static double mono(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec / 1e9;
}
static void rnd(unsigned char *b, int n) {
  FILE *f = fopen("/dev/urandom", "rb");
  int got = f ? (int)fread(b, 1, (size_t)n, f) : 0;
  if (f)
    fclose(f);
  for (int i = got; i < n; i++)
    b[i] = (unsigned char)(rand() ^ (int)(mono() * 1e6));
}
static void hex(const unsigned char *b, int n, char *out) {
  for (int i = 0; i < n; i++)
    sprintf(out + 2 * i, "%02x", b[i]);
}
static void nonblock(int fd) {
  int fl = fcntl(fd, F_GETFL, 0);
  fcntl(fd, F_SETFL, fl | O_NONBLOCK);
}

/* ---- the TV's id, its MAC (for waking it), the phones' tokens ---- */
static void ids(void) {
  const char *id = H.get("castId", "");
  if (strlen(id) == 36)
    snprintf(tvId, sizeof tvId, "%s", id);
  else {
    unsigned char b[16];
    char x[33];
    rnd(b, 16);
    b[6] = (b[6] & 0x0f) | 0x40;
    b[8] = (b[8] & 0x3f) | 0x80;
    hex(b, 16, x);
    snprintf(tvId, sizeof tvId, "%.8s-%.4s-%.4s-%.4s-%.12s", x, x + 8, x + 12, x + 16, x + 20);
    H.set("castId", tvId);
  }
}
static void mac_read(void) {
  mac[0] = 0;
  struct ifaddrs *ifs = NULL;
  if (getifaddrs(&ifs) != 0)
    return;
  for (struct ifaddrs *i = ifs; i; i = i->ifa_next) {
    if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || (i->ifa_flags & IFF_LOOPBACK) || !(i->ifa_flags & IFF_UP))
      continue;
    char p[128];
    snprintf(p, sizeof p, "/sys/class/net/%s/address", i->ifa_name);
    FILE *f = fopen(p, "r"); /* (Linux: webOS, Android TV) */
    if (f) {
      if (fgets(mac, sizeof mac, f))
        mac[strcspn(mac, "\r\n")] = 0;
      fclose(f);
    }
    if (mac[0])
      break;
  }
  freeifaddrs(ifs);
}
static int token_ok(const char *t) {
  if (!t || strlen(t) != 32)
    return 0;
  const char *l = H.get("castTokens", "");
  for (const char *p = l; (p = strstr(p, t)); p += 32)
    if ((p == l || p[-1] == ',') && (p[32] == 0 || p[32] == ','))
      return 1;
  return 0;
}
static void token_new(char out[33]) {
  unsigned char b[16];
  rnd(b, 16);
  hex(b, 16, out);
  const char *l = H.get("castTokens", "");
  char nl[MAXTOK * 33 + 8];
  snprintf(nl, sizeof nl, "%s", out);
  int n = 1;
  for (const char *p = l; *p && n < MAXTOK;) {
    size_t k = strcspn(p, ",");
    if (k == 32) {
      size_t at = strlen(nl);
      snprintf(nl + at, sizeof nl - at, ",%.32s", p);
      n++;
    }
    p += k;
    if (*p == ',')
      p++;
  } /* newest first, the oldest let go */
  H.set("castTokens", nl);
}

/* ---- sending ---- */
/* The buffers start small and grow as a message needs them, up to most; a phone that goes takes its own with it. They
   always keep a byte more than asked for (the 0 after a text). 0: too long, or no memory */
static int room(char **b, int *cap, int need, int most) {
  if (need < *cap)
    return 1;
  if (need > most)
    return 0;
  int n = *cap ? *cap : 4096;
  while (n <= need)
    n *= 2;
  char *p = realloc(*b, (size_t)n);
  if (!p)
    return 0;
  *b = p;
  *cap = n;
  return 1;
}
static void flush(Client *c) {
  while (c->outN > 0) {
    ssize_t k = send(c->fd, c->out, (size_t)c->outN, SEND_FLAGS);
    if (k <= 0)
      return;
    memmove(c->out, c->out + k, (size_t)(c->outN - k));
    c->outN -= (int)k;
  }
}
static int cap_of(const Client *c) {
  return c->auth ? MSGCAP : INCAP;
}
static int put(Client *c, const void *b, int n) {
  if (!room(&c->out, &c->outCap, c->outN + n, cap_of(c)))
    return 0; /* (a phone not reading: dropped, never waited on) */
  memcpy(c->out + c->outN, b, (size_t)n);
  c->outN += n;
  flush(c);
  return 1;
}
/* 0: not sent (the whole frame or nothing) */
static int send_frame(Client *c, int op, const char *s, int n) {
  unsigned char h[10] = { (unsigned char)(0x80 | op) };
  int hl = 2;
  if (n < 126)
    h[1] = (unsigned char)n;
  else if (n < 65536) {
    h[1] = 126;
    h[2] = (unsigned char)(n >> 8);
    h[3] = (unsigned char)(n & 255);
    hl = 4;
  } else {
    h[1] = 127; /* (eight bytes of length, the upper four 0) */
    for (int i = 0; i < 4; i++)
      h[6 + i] = (unsigned char)((unsigned)n >> (24 - 8 * i));
    hl = 10;
  }
  if (n > MSGCAP - hl || !room(&c->out, &c->outCap, c->outN + hl + n, cap_of(c)))
    return 0;
  return put(c, h, hl) && put(c, s, n);
}
static void send_close(Client *c, int code) {
  char b[2] = { (char)(code >> 8), (char)(code & 255) };
  send_frame(c, 8, b, 2);
}
static int send_json(Client *c, cJSON *j) {
  char *s = cJSON_PrintUnformatted(j);
  int ok = s && send_frame(c, 1, s, (int)strlen(s));
  free(s);
  cJSON_Delete(j);
  return ok;
}
static void send_t(Client *c, const char *t) {
  cJSON *j = cJSON_CreateObject();
  cJSON_AddStringToObject(j, "t", t);
  send_json(c, j);
}
static void send_err(Client *c, const char *msg) {
  cJSON *j = cJSON_CreateObject();
  cJSON_AddStringToObject(j, "t", "error");
  cJSON_AddStringToObject(j, "msg", msg);
  send_json(c, j);
}

int cast_phones(void) {
  int n = 0;
  for (int i = 0; i < MAXC; i++)
    if (C[i].fd >= 0 && C[i].auth)
      n++;
  return n;
}
static void pairing_end(void) {
  if (codeFor >= 0) {
    codeFor = -1;
    code[0] = 0;
    if (H.pairing)
      H.pairing("");
  }
}
static void later_drop(void) {
  free(later.msg);
  memset(&later, 0, sizeof later);
}
static void drop(Client *c) {
  int was = c->auth, idx = (int)(c - C);
  flush(c);
  close(c->fd);
  free(c->in);
  free(c->out);
  free(c->msg);
  memset(c, 0, sizeof *c);
  c->fd = -1;
  if (later.msg && later.from == idx)
    later_drop();
  if (codeFor == idx)
    pairing_end();
  if (was && H.connected)
    H.connected(cast_phones());
}

static unsigned fnv(const char *s) {
  unsigned h = 2166136261u;
  for (; *s; s++)
    h = (h ^ (unsigned char)*s) * 16777619u;
  return h | 1;
}
/* ---- the phone's messages ---- */
static const char *js(const cJSON *o, const char *k) {
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
  return cJSON_IsString(v) ? v->valuestring : "";
}
static double jn(const cJSON *o, const char *k) {
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
  return cJSON_IsNumber(v) ? v->valuedouble : 0;
}
/* a play while H.wait has a reason against it: kept and its phone told why. 1: not to be played now */
static int keep_play(Client *c, const char *s, const char *title) {
  later_drop(); /* (the last one counts) */
  const char *why = H.wait ? H.wait() : NULL;
  if (!why)
    return 0;
  if (*why)
    send_err(c, why);
  if (!(later.msg = strdup(s)))
    return 1;
  later.from = (int)(c - C);
  later.at = mono();
  later.seek = -1;
  snprintf(later.title, sizeof later.title, "%s", title);
  snprintf(later.why, sizeof later.why, "%s", why);
  fprintf(stderr, "[cast] play \"%s\" waits%s%s\n", title, *why ? ": " : "", why);
  return 1;
}
static void on_msg(Client *c, const char *s) {
  if (H.accept_commands && !H.accept_commands())
    return; /* (a message already read when the app stopped taking commands, Kids mode) */
  cJSON *j = cJSON_Parse(s);
  if (!j)
    return;
  const char *t = js(j, "t");
  double now = mono();
  if (!strcmp(t, "pair")) {
    /* A code is one phone's (the one that asked), for two minutes or until it goes. Asking again shows the same code;
       another phone cannot replace it. Only that phone's guesses count, and the misses are kept across new codes and
       reconnections (a fresh code no longer wipes them): the third locks pairing for 1, 2, 4, 8, then 15 minutes, back
       to 1 an hour after the last lock. Before, asking for a new code every two guesses never reached the lock. */
    const char *cd = js(j, "code");
    int me = (int)(c - C);
    if (codeFor >= 0 && now - codeAt > 120)
      pairing_end(); /* (gone before this message counts: the tick's own check runs after the phones are read) */
    if (lockouts && now - lockAt > 3600)
      lockouts = 0;
    if (now < lockUntil)
      send_err(c, "locked");
    else if (!*cd) {
      if (codeFor >= 0 && codeFor != me)
        send_err(c, "locked"); /* another phone's code is up (two minutes at most) */
      else {
        if (codeFor != me) {
          unsigned char b[2];
          rnd(b, 2);
          snprintf(code, sizeof code, "%04d", ((b[0] << 8) | b[1]) % 10000);
          codeFor = me;
          codeAt = now;
        }
        fprintf(stderr, "[cast] pairing asked%s%s\n", getenv("SB_CAST_DEBUG") ? ", code " : "",
                getenv("SB_CAST_DEBUG") ? code : ""); /* (the code itself only in development) */
        if (H.pairing)
          H.pairing(code);
      }
    } else if (codeFor == me && !strcmp(cd, code)) {
      char tok[33];
      token_new(tok);
      pairing_end();
      wrong = 0;
      lockouts = 0;
      cJSON *r = cJSON_CreateObject();
      cJSON_AddStringToObject(r, "t", "paired");
      cJSON_AddStringToObject(r, "token", tok);
      send_json(c, r);
      fprintf(stderr, "[cast] paired\n");
    } else if (codeFor != me)
      send_err(c, "wrong code"); /* no code of its own to guess: not counted against the phone that has one */
    else {
      if (++wrong >= 3) {
        lockouts++;
        lockAt = now;
        double secs = 60.0 * (1 << (lockouts < 5 ? lockouts - 1 : 4));
        lockUntil = now + (secs < 900 ? secs : 900);
        pairing_end();
        wrong = 0;
        send_err(c, "locked");
        fprintf(stderr, "[cast] pairing locked for %.0f s\n", secs < 900 ? secs : 900);
      } else
        send_err(c, "wrong code");
    }
  } else if (!strcmp(t, "hello")) {
    if (token_ok(js(j, "token"))) {
      c->auth = 1;
      c->lastS = -1;
      cJSON *r = cJSON_CreateObject();
      cJSON_AddStringToObject(r, "t", "ready");
      cJSON_AddStringToObject(r, "name", H.name ? H.name() : "TV");
      send_json(c, r);
      fprintf(stderr, "[cast] phone connected\n");
      if (H.connected)
        H.connected(cast_phones());
    } else {
      send_t(c, "denied");
      drop(c);
    }
  } else if (c->auth) {
    if (later.msg && (!strcmp(t, "stop") || (!strcmp(t, "key") && !strcmp(js(j, "k"), "home"))))
      later_drop(); /* (and on to what is open, as ever) */
    if (later.msg && !strcmp(t, "seek"))
      later.seek = jn(j, "pos") > 0 ? jn(j, "pos") : 0; /* of the video that waits */
    else if (!strcmp(t, "play") && *js(j, "url") && keep_play(c, s, js(j, "title"))) {
      /* (later_tick plays it) */
    } else if (!strcmp(t, "play")) {
      CastSub subs[16];
      int ns = 0;
      const cJSON *sl = cJSON_GetObjectItemCaseSensitive(j, "subs"), *e;
      cJSON_ArrayForEach(e, sl) {
        if (ns < 16 && *js(e, "url")) {
          subs[ns].url = js(e, "url");
          subs[ns].lang = js(e, "lang");
          ns++;
        }
      }
      const cJSON *m = cJSON_GetObjectItemCaseSensitive(j, "meta");
      CastPlay p = { js(j, "url"),         js(j, "title"),        js(m, "type"), js(m, "id"),
                     js(m, "poster"),      js(m, "background"),   js(m, "logo"), jn(j, "pos"),
                     (int)jn(m, "season"), (int)jn(m, "episode"), subs,          ns };
      if (*p.url && H.play) {
        fprintf(stderr, "[cast] play \"%s\" at %.0f s, %d subtitles\n", p.title, p.pos, ns);
        H.play(&p);
      } else
        send_err(c, "no url");
    } else if (!strcmp(t, "pause"))
      H.cmd(1, 0);
    else if (!strcmp(t, "resume"))
      H.cmd(2, 0);
    else if (!strcmp(t, "seek"))
      H.cmd(3, jn(j, "pos"));
    else if (!strcmp(t, "stop"))
      H.cmd(4, 0);
    else if (!strcmp(t, "account")) {
      const cJSON *u = cJSON_GetObjectItemCaseSensitive(j, "user");
      char *us = u ? cJSON_PrintUnformatted(u) : NULL;
      if (H.account)
        H.account(js(j, "authKey"), us ? us : "");
      free(us);
    } else if (!strcmp(t, "settings")) {
      static const char *K[] = { "autoBest",     "subsLang",        "defaultAudioTrack", "enableDefaultAudioTrack",
                                 "subtitleSize", "subsColor",       "subsBgStyle",       "subsOutlineColor",
                                 "subsAssStyle", "enableNextVideo", "bingeWatch",        "seekStep",
                                 "aspectMode",   "bgTrailer",       "bgTrailerVol",      "uiSound",
                                 "uiSoundVol",   "accent",          "ssDelay",           "uiLang",
                                 "subsOpacity",  "forceOrigAudio",  "autoSkipIntro",     "subsEdge",
                                 "instantSeek" };
      /* (every setting the phone and the TV share, the language too; never one of this TV's own: its USB drive, Dolby
       * Vision conversion) */
      const cJSON *pr = cJSON_GetObjectItemCaseSensitive(j, "prefs");
      for (int i = 0; i < (int)(sizeof K / sizeof *K); i++) {
        const cJSON *v = cJSON_GetObjectItemCaseSensitive(pr, K[i]);
        if (cJSON_IsString(v) && strlen(v->valuestring) < 64 && H.pref)
          H.pref(K[i], v->valuestring);
      }
    } else if (!strcmp(t, "sub") || !strcmp(t, "audio")) {
      if (H.track) {
        H.track(t, js(j, "id"), 0);
        c->trHash = 0;
      }
    } /* (the new choice told back at once) */
    else if (!strcmp(t, "tracks?")) {
      char *tr = H.tracks ? H.tracks() : NULL; /* asked: the tracks now, or empty lists when nothing plays */
      const char *empty = "{\"t\":\"tracks\",\"subs\":[],\"audio\":[],\"sub\":\"off\",\"aud\":\"\"}";
      const char *m = tr ? tr : empty;
      c->trHash = send_frame(c, 1, m, (int)strlen(m)) && tr ? fnv(tr) : 0;
      free(tr);
    } else if (!strcmp(t, "subdelay")) {
      if (H.track) {
        H.track(t, "", (int)jn(j, "ms"));
        c->trHash = 0;
      }
    } else if (!strcmp(t, "key")) {
      static const char *K[] = { "up", "down", "left", "right", "ok", "back", "home", "play", "pause" };
      const char *k = js(j, "k");
      for (int i = 0; i < 9; i++)
        if (!strcmp(k, K[i])) {
          if (H.key)
            H.key(CAST_K_UP + i);
          break;
        }
    }
  } /* (anything else before hello: no answer) */
  cJSON_Delete(j);
}

/* ---- the handshake and the frames ---- */
static int lan(const struct sockaddr_in *a) {
  uint32_t ip = ntohl(a->sin_addr.s_addr);
  return (ip >> 24) == 10 || (ip >> 20) == 0xAC1 || (ip >> 16) == 0xC0A8 || (ip >> 16) == 0xA9FE || (ip >> 24) == 127;
}
static void handshake(Client *c) {
  c->in[c->inN] = 0;
  char *end = strstr(c->in, "\r\n\r\n");
  if (!end) {
    if (c->inN > 8000)
      drop(c);
    return;
  }
  char key[128] = "", ver[16] = "";
  int up = 0;
  for (char *l = c->in; l && l < end; l = strstr(l, "\r\n") ? strstr(l, "\r\n") + 2 : NULL) {
    if (!strncasecmp(l, "Sec-WebSocket-Key:", 18)) {
      const char *v = l + 18;
      while (*v == ' ')
        v++;
      snprintf(key, sizeof key, "%.*s", (int)strcspn(v, "\r\n "), v);
    } else if (!strncasecmp(l, "Sec-WebSocket-Version:", 22)) {
      const char *v = l + 22;
      while (*v == ' ')
        v++;
      snprintf(ver, sizeof ver, "%.*s", (int)strcspn(v, "\r\n "), v);
    } else if (!strncasecmp(l, "Upgrade:", 8)) {
      const char *v = l + 8;
      while (*v == ' ')
        v++;
      up = !strncasecmp(v, "websocket", 9);
    }
  }
  if (strncmp(c->in, "GET ", 4) || !up) {
    const char *r = "HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
    put(c, r, (int)strlen(r));
    drop(c);
    return;
  } /* (RFC 6455 4.2.1) */
  if (strcmp(ver, "13")) {
    const char *r =
        "HTTP/1.1 426 Upgrade Required\r\nSec-WebSocket-Version: 13\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
    put(c, r, (int)strlen(r));
    drop(c);
    return;
  }
  if (!key[0]) {
    const char *r = "HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\n\r\n";
    put(c, r, (int)strlen(r));
    drop(c);
    return;
  }
  char cat[200];
  snprintf(cat, sizeof cat, "%s258EAFA5-E914-47DA-95CA-C5AB0DC85B11", key);
  unsigned char d[20];
  ws_sha1((const unsigned char *)cat, strlen(cat), d);
  char acc[40];
  ws_b64(d, 20, acc);
  char r[256];
  int n = snprintf(
      r, sizeof r,
      "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: %s\r\n\r\n",
      acc);
  put(c, r, n);
  c->ws = 1;
  int used = (int)(end + 4 - c->in);
  memmove(c->in, c->in + used, (size_t)(c->inN - used));
  c->inN -= used;
}
static void frames(Client *c) {
  while (c->fd >= 0 && c->inN >= 2) {
    unsigned char *b = (unsigned char *)c->in;
    int fin = b[0] & 128, op = b[0] & 15, masked = b[1] & 128;
    uint64_t n = b[1] & 127;
    int hl = 2;
    int most = cap_of(c) - 16; /* (a play comes with every subtitle the phone's addons found) */
    if (b[0] & 0x70) {
      send_close(c, 1002);
      drop(c);
      return;
    } /* (no extensions were agreed) */
    if (n == 126) {
      if (c->inN < 4)
        return;
      n = (uint64_t)b[2] << 8 | b[3];
      hl = 4;
    } else if (n == 127) {
      if (c->inN < 10)
        return;
      n = 0;
      for (int i = 2; i < 10; i++)
        n = n << 8 | b[i];
      hl = 10;
    }
    if (!masked) {
      send_close(c, 1002);
      drop(c);
      return;
    } /* a client's frames are masked (5.1) */
    if (n > (uint64_t)most || (op >= 8 && (n > 125 || !fin))) {
      send_close(c, n > (uint64_t)most ? 1009 : 1002);
      drop(c);
      return;
    }
    if ((uint64_t)c->inN < hl + 4 + n)
      return;
    unsigned char *mk = b + hl, *p = b + hl + 4;
    for (uint64_t i = 0; i < n; i++)
      p[i] ^= mk[i & 3];
    c->heardAt = mono();
    if (op == 8) {
      if (n >= 2)
        send_frame(c, 8, (const char *)p, 2);
      else
        send_frame(c, 8, "", 0);
      drop(c);
      return;
    } /* the close echoed */
    else if (op == 9)
      send_frame(c, 10, (const char *)p, (int)n);
    else if (op == 1 || op == 2 ||
             op == 0) { /* data: whole, or its fragments joined (5.4); control frames may come between them */
      if (op != 0) {
        c->msgN = 0;
        c->msgOp = op;
      } else if (!c->msgOp) {
        send_close(c, 1002);
        drop(c);
        return;
      }
      if (!room(&c->msg, &c->msgCap, c->msgN + (int)n, most)) {
        send_close(c, 1009);
        drop(c);
        return;
      }
      memcpy(c->msg + c->msgN, p, (size_t)n);
      c->msgN += (int)n;
      if (fin) {
        int mo = c->msgOp;
        c->msgOp = 0;
        c->msg[c->msgN] = 0;
        if (mo == 1)
          on_msg(c, c->msg); /* (binary: not used) */
      }
    } else if (op != 10) {
      send_close(c, 1002);
      drop(c);
      return;
    }
    int used = hl + 4 + (int)n;
    if (c->fd < 0)
      return; /* (gone while its message was read, and its buffers with it) */
    memmove(c->in, c->in + used, (size_t)(c->inN - used));
    c->inN -= used;
  }
}

/* ---- the state, about once a second while something plays, at once on a change ---- */
/* the subtitles and audio: told when they change (a list arriving, a pick here or on the phone), checked a few times a
 * second */
static void tracks(double now) {
  static double at;
  if (now - at < 0.3 || !H.tracks)
    return;
  at = now;
  char *s = NULL;
  unsigned h = 0;
  for (int i = 0; i < MAXC; i++) {
    Client *c = &C[i];
    if (c->fd < 0 || !c->auth)
      continue;
    if (!s) {
      s = H.tracks();
      if (!s)
        break;
      h = fnv(s);
    }
    if (c->trHash != h && send_frame(c, 1, s, (int)strlen(s)))
      c->trHash = h; /* (not sent: tried again) */
  }
  free(s);
}
static void states(double now) {
  static const char *S[] = { "idle", "loading", "playing", "paused", "ended", "error" };
  char title[256];
  double pos, du;
  int s = -1;
  for (int i = 0; i < MAXC; i++) {
    Client *c = &C[i];
    if (c->fd < 0 || !c->auth)
      continue;
    if (s < 0) {
      s = H.state ? H.state(&pos, &du, title, sizeof title) : CAST_IDLE;
      if (s < 0 || s > 5)
        s = 0;
      if (s == CAST_IDLE && later.msg) { /* nothing open: the one that waits is what the phone is told about */
        s = CAST_LOADING;
        snprintf(title, sizeof title, "%s", later.title);
      }
    }
    if (s == c->lastS && (s == CAST_IDLE || s == CAST_ENDED || s == CAST_ERROR || now - c->lastAt < 1.0))
      continue;
    c->lastAt = now;
    cJSON *j = cJSON_CreateObject();
    cJSON_AddStringToObject(j, "t", "state");
    cJSON_AddStringToObject(j, "s", S[s]);
    cJSON_AddNumberToObject(j, "pos", (int)(pos * 10) / 10.0);
    cJSON_AddNumberToObject(j, "dur", (int)du);
    cJSON_AddStringToObject(j, "title", title);
    c->lastS = send_json(c, j) ? s : -1;
  }
}
/* the play that waits: started once nothing is against it, let go after a minute. A new reason (the app is in front
   again, and now asks who is watching) is told too, and has a minute of its own */
static void later_tick(double now) {
  if (!later.msg)
    return;
  const char *why = H.wait ? H.wait() : NULL;
  Client *c = &C[later.from];
  if (why && strncmp(why, later.why, sizeof later.why - 1)) {
    snprintf(later.why, sizeof later.why, "%s", why);
    later.at = now;
    if (*why)
      send_err(c, why);
  } else if (why && now - later.at > KEEP_S) {
    fprintf(stderr, "[cast] the play that waited is let go\n");
    later_drop();
  }
  if (why)
    return;
  char *msg = later.msg;
  double seek = later.seek;
  later.msg = NULL;
  later_drop();
  on_msg(c, msg);
  free(msg);
  if (seek >= 0 && H.cmd)
    H.cmd(3, seek);
}

static void sockets_open(void) {
  int one = 1;
  struct sockaddr_in a;
  memset(&a, 0, sizeof a);
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(INADDR_ANY);
  udp = socket(AF_INET, SOCK_DGRAM, 0);
  if (udp >= 0) {
    setsockopt(udp, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    setsockopt(udp, SOL_SOCKET, SO_BROADCAST, &one, sizeof one);
    a.sin_port = htons(CAST_UDP_PORT);
    if (bind(udp, (struct sockaddr *)&a, sizeof a) != 0) {
      close(udp);
      udp = -1;
    } else
      nonblock(udp);
  }
  lis = socket(AF_INET, SOCK_STREAM, 0);
  if (lis >= 0) {
    setsockopt(lis, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    a.sin_port = htons(CAST_WS_PORT);
    if (bind(lis, (struct sockaddr *)&a, sizeof a) != 0 || listen(lis, 4) != 0) {
      close(lis);
      lis = -1;
    } else
      nonblock(lis);
  }
}
static void sockets_close(void) {
  if (udp >= 0)
    close(udp);
  if (lis >= 0)
    close(lis);
  udp = lis = -1;
}
int cast_start(const CastHooks *h) {
  if (on)
    return 1;
  H = *h;
  for (int i = 0; i < MAXC; i++)
    C[i].fd = -1;
  ids();
  mac_read();
  sockets_open();
  on = udp >= 0 || lis >= 0;
  fprintf(stderr, "[cast] receiver: discovery %s, control %s, mac %s\n", udp >= 0 ? "on" : "off",
          lis >= 0 ? "on" : "off", mac[0] ? "known" : "unknown");
  return lis >= 0;
}
/* what a phone that looks for TVs is told, a line of JSON */
static char *about(void) {
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "id", tvId);
  cJSON_AddStringToObject(o, "name", H.name ? H.name() : "TV");
  cJSON_AddStringToObject(o, "plat", H.plat);
  cJSON_AddStringToObject(o, "ver", H.ver);
  cJSON_AddNumberToObject(o, "port", CAST_WS_PORT);
  cJSON_AddStringToObject(o, "mac", mac);
  cJSON_AddBoolToObject(o, "paired", H.get("castTokens", "")[0] != 0);
  char *t = cJSON_PrintUnformatted(o);
  cJSON_Delete(o);
  return t;
}
void cast_tick(void) {
  if (!on)
    return;
  double now = mono();
  static int bad;
  if (reopenAt && now >= reopenAt) { /* both: the phones look for the one and connect to the other */
    sockets_close();
    sockets_open();
    reopenAt = lis >= 0 ? 0 : now + 1; /* (not free: tried again in a moment) */
    if (lis >= 0)
      fprintf(stderr, "[cast] the system had closed the receiver's ports: open again\n");
  }
  if (udp >= 0)
    for (int k = 0; k < 8; k++) {
      char b[64];
      struct sockaddr_in from;
      socklen_t fl = sizeof from;
      ssize_t n = recvfrom(udp, b, sizeof b - 1, 0, (struct sockaddr *)&from, &fl);
      if (n <= 0)
        break;
      b[n] = 0;
      if (strncmp(b, "SBORIGIN?", 9) || !lan(&from))
        continue;
      static double macAt;
      if (!mac[0] && now >= macAt) { /* (the network came after the start) */
        macAt = now + 5;
        mac_read();
      }
      char *r = about();
      if (r)
        sendto(udp, r, strlen(r), 0, (struct sockaddr *)&from, fl);
      free(r);
    }
  if (lis >= 0)
    for (int k = 0; k < 2; k++) {
      struct sockaddr_in from;
      socklen_t fl = sizeof from;
      int fd = accept(lis, (struct sockaddr *)&from, &fl);
      if (fd < 0) {
        if (sock_gone(lis, errno, &bad))
          reopenAt = now;
        break;
      }
      int slot = -1;
      for (int i = 0; i < MAXC; i++)
        if (C[i].fd < 0) {
          slot = i;
          break;
        }
      if (slot < 0 || !lan(&from)) {
        close(fd);
        continue;
      } /* (LAN only; four phones at most) */
      nonblock(fd);
      int one = 1;
      setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
#ifdef SO_NOSIGPIPE
      setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
      Client *c = &C[slot];
      c->fd = fd;
      c->ws = c->auth = 0;
      c->inN = c->outN = 0;
      c->lastS = -1;
      c->lastAt = 0;
      c->heardAt = c->pingAt = mono();
      c->msgN = c->msgOp = 0;
    }
  for (int i = 0; i < MAXC; i++) {
    Client *c = &C[i];
    if (c->fd < 0)
      continue;
    for (;;) {
      if (!room(&c->in, &c->inCap, c->inN + 1, cap_of(c))) {
        drop(c);
        break;
      }
      ssize_t n = recv(c->fd, c->in + c->inN, (size_t)(c->inCap - 1 - c->inN), 0);
      if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
        drop(c);
        break;
      }
      if (n < 0)
        break;
      c->inN += (int)n;
      c->heardAt = now;
      if (!c->ws)
        handshake(c);
      if (c->fd >= 0 && c->ws)
        frames(c);
      if (c->fd < 0)
        break;
    }
    if (c->fd < 0)
      continue;
    /* a phone gone without a word (out of Wi-Fi, asleep): pinged after 20 s of silence, let go after 60 (a socket never
     * upgraded, after 10) */
    if (!c->ws && now - c->heardAt > 10) {
      drop(c);
      continue;
    }
    if (c->ws && now - c->heardAt > 60) {
      send_close(c, 1001);
      drop(c);
      continue;
    }
    if (c->ws && now - c->heardAt > 20 && now - c->pingAt > 20) {
      c->pingAt = now;
      send_frame(c, 9, "", 0);
    }
    flush(c);
  }
  if (codeFor >= 0 && now - codeAt > 120)
    pairing_end(); /* a code not typed in two minutes goes */
  later_tick(now);
  states(now);
  tracks(now);
}
void cast_stop(void) {
  for (int i = 0; i < MAXC; i++)
    if (C[i].fd >= 0)
      drop(&C[i]);
  sockets_close();
  reopenAt = 0;
  on = 0;
}

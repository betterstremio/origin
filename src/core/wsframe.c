/* WebSocket client framing (wsframe.h). */
#include "core/wsframe.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* ---- SHA-1 and base64, for the handshake only ---- */
static uint32_t rol(uint32_t v, int s) {
  return (v << s) | (v >> (32 - s));
}
void ws_sha1(const unsigned char *msg, size_t len, unsigned char out[20]) {
  uint32_t h[5] = { 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0 };
  size_t ml = len + 9, nb = (ml + 63) / 64;
  unsigned char *m = calloc(nb, 64);
  if (!m) {
    memset(out, 0, 20);
    return;
  }
  memcpy(m, msg, len);
  m[len] = 0x80;
  uint64_t bits = (uint64_t)len * 8;
  for (int i = 0; i < 8; i++)
    m[nb * 64 - 1 - i] = (unsigned char)(bits >> (8 * i));
  for (size_t b = 0; b < nb; b++) {
    uint32_t w[80];
    const unsigned char *p = m + b * 64;
    for (int i = 0; i < 16; i++)
      w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 | (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
    for (int i = 16; i < 80; i++)
      w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    uint32_t a = h[0], bb = h[1], c = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 80; i++) {
      uint32_t f, k;
      if (i < 20) {
        f = (bb & c) | (~bb & d);
        k = 0x5A827999;
      } else if (i < 40) {
        f = bb ^ c ^ d;
        k = 0x6ED9EBA1;
      } else if (i < 60) {
        f = (bb & c) | (bb & d) | (c & d);
        k = 0x8F1BBCDC;
      } else {
        f = bb ^ c ^ d;
        k = 0xCA62C1D6;
      }
      uint32_t t = rol(a, 5) + f + e + k + w[i];
      e = d;
      d = c;
      c = rol(bb, 30);
      bb = a;
      a = t;
    }
    h[0] += a;
    h[1] += bb;
    h[2] += c;
    h[3] += d;
    h[4] += e;
  }
  free(m);
  for (int i = 0; i < 5; i++) {
    out[4 * i] = h[i] >> 24;
    out[4 * i + 1] = h[i] >> 16;
    out[4 * i + 2] = h[i] >> 8;
    out[4 * i + 3] = h[i];
  }
}
void ws_b64(const unsigned char *in, int n, char *out) {
  static const char *A = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  int o = 0;
  for (int i = 0; i < n; i += 3) {
    uint32_t v = (uint32_t)in[i] << 16 | (i + 1 < n ? (uint32_t)in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
    out[o++] = A[v >> 18 & 63];
    out[o++] = A[v >> 12 & 63];
    out[o++] = i + 1 < n ? A[v >> 6 & 63] : '=';
    out[o++] = i + 2 < n ? A[v & 63] : '=';
  }
  out[o] = 0;
}

/* ---- the opening ---- */
int ws_url_parse(const char *url, int *tls, char *hostport, size_t hcap, char *base, size_t bcap, char *path,
                 size_t pcap) {
  const char *p;
  if (!strncasecmp(url, "wss://", 6)) {
    *tls = 1;
    p = url + 6;
  } else if (!strncasecmp(url, "ws://", 5)) {
    *tls = 0;
    p = url + 5;
  } else
    return 0;
  size_t hl = strcspn(p, "/?#");
  if (!hl || hl >= hcap)
    return 0;
  memcpy(hostport, p, hl);
  hostport[hl] = 0;
  if (strchr(hostport, '@'))
    return 0; /* (no credentials in an address) */
  const char *rest = p + hl;
  int n = snprintf(base, bcap, "%s://%s/", *tls ? "https" : "http", hostport);
  if (n < 0 || (size_t)n >= bcap)
    return 0;
  if (*rest == '/')
    n = snprintf(path, pcap, "%s", rest);
  else if (*rest == '?')
    n = snprintf(path, pcap, "/%s", rest);
  else
    n = snprintf(path, pcap, "/");
  return n > 0 && (size_t)n < pcap;
}
#define WS_GUID "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
size_t ws_request(char *out, size_t cap, const char *host, const char *path, const unsigned char nonce[16],
                  const char *userAgent, char key[32]) {
  ws_b64(nonce, 16, key); /* 24 characters */
  int n =
      snprintf(out, cap,
               "GET %s HTTP/1.1\r\nHost: %s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: %s\r\n"
               "Sec-WebSocket-Version: 13\r\n%s%s%s\r\n",
               path, host, key, userAgent ? "User-Agent: " : "", userAgent ? userAgent : "", userAgent ? "\r\n" : "");
  return n > 0 && (size_t)n < cap ? (size_t)n : 0;
}
/* the value of a header in the headers' text (up to its line's end), trimmed, into out; 1 when there */
static int header_value(const char *h, size_t n, const char *name, char *out, size_t cap) {
  size_t nl = strlen(name);
  const char *end = h + n;
  for (const char *p = h; p < end;) {
    const char *eol = memchr(p, '\n', (size_t)(end - p));
    if (!eol)
      eol = end;
    if ((size_t)(eol - p) > nl && !strncasecmp(p, name, nl) && p[nl] == ':') {
      const char *v = p + nl + 1, *e = eol;
      while (v < e && (*v == ' ' || *v == '\t'))
        v++;
      while (e > v && (e[-1] == '\r' || e[-1] == ' ' || e[-1] == '\t'))
        e--;
      size_t k = (size_t)(e - v);
      if (k >= cap)
        return 0;
      memcpy(out, v, k);
      out[k] = 0;
      return 1;
    }
    p = eol + 1;
  }
  return 0;
}
/* a comma-separated list holds the token (any case) */
static int has_token(const char *list, const char *tok) {
  size_t tl = strlen(tok);
  for (const char *p = list; *p;) {
    while (*p == ' ' || *p == ',' || *p == '\t')
      p++;
    const char *e = p;
    while (*e && *e != ',' && *e != ' ' && *e != '\t')
      e++;
    if ((size_t)(e - p) == tl && !strncasecmp(p, tok, tl))
      return 1;
    p = e;
  }
  return 0;
}
int ws_check_response(const char *buf, size_t n, const char *key) {
  const char *end = NULL;
  for (size_t i = 0; i + 3 < n; i++)
    if (!memcmp(buf + i, "\r\n\r\n", 4)) {
      end = buf + i + 4;
      break;
    }
  if (!end)
    return n > 8192 ? -1 : 0; /* a header block this long is not a WebSocket server's */
  size_t hl = (size_t)(end - buf);
  if (hl < 12 || strncmp(buf, "HTTP/1.", 7) || buf[8] != ' ' || strncmp(buf + 9, "101", 3))
    return -1;
  char v[128];
  if (!header_value(buf, hl, "Upgrade", v, sizeof v) || strcasecmp(v, "websocket"))
    return -1;
  /* (a "Connection: keep-alive, Upgrade" is valid: a list) */
  if (!header_value(buf, hl, "Connection", v, sizeof v) || !has_token(v, "upgrade"))
    return -1;
  char cat[96], acc[32], got[64];
  unsigned char d[20];
  snprintf(cat, sizeof cat, "%s%s", key, WS_GUID);
  ws_sha1((const unsigned char *)cat, strlen(cat), d);
  ws_b64(d, 20, acc);
  if (!header_value(buf, hl, "Sec-WebSocket-Accept", got, sizeof got) || strcmp(got, acc))
    return -1;
  return (int)hl;
}

/* ---- frames out ---- */
size_t ws_encode(unsigned char *out, size_t cap, int op, const void *payload, size_t n, const unsigned char mask[4]) {
  if (op >= 8 && n > 125)
    return 0;
  size_t h = n < 126 ? 2 : n < 65536 ? 4 : 10;
  if (cap < h + 4 || n > cap - h - 4)
    return 0;
  out[0] = (unsigned char)(0x80 | (op & 15));
  if (n < 126)
    out[1] = (unsigned char)(0x80 | n);
  else if (n < 65536) {
    out[1] = 0x80 | 126;
    out[2] = (unsigned char)(n >> 8);
    out[3] = (unsigned char)n;
  } else {
    out[1] = 0x80 | 127;
    for (int i = 0; i < 8; i++)
      out[2 + i] = (unsigned char)((uint64_t)n >> (8 * (7 - i)));
  }
  memcpy(out + h, mask, 4);
  const unsigned char *p = payload;
  for (size_t i = 0; i < n; i++)
    out[h + 4 + i] = p[i] ^ mask[i & 3];
  return h + 4 + n;
}

/* ---- frames in ---- */
void ws_reader_init(WsReader *r, size_t maxMessage) {
  memset(r, 0, sizeof *r);
  r->max = maxMessage;
}
void ws_reader_free(WsReader *r) {
  free(r->buf);
  free(r->msg);
  memset(r, 0, sizeof *r);
}
static int grow(unsigned char **p, size_t *cap, size_t need) {
  if (need <= *cap)
    return 1;
  size_t c = *cap ? *cap : 256;
  while (c < need)
    c *= 2;
  unsigned char *q = realloc(*p, c);
  if (!q)
    return 0;
  *p = q;
  *cap = c;
  return 1;
}
int ws_feed(WsReader *r, const unsigned char *data, size_t n, WsMsgCb cb, void *ud) {
  if (r->bad)
    return -1;
  if (!grow(&r->buf, &r->cap, r->len + n)) {
    r->bad = 1;
    return -1;
  }
  memcpy(r->buf + r->len, data, n);
  r->len += n;
  size_t at = 0;
  while (r->len - at >= 2) {
    const unsigned char *f = r->buf + at;
    int fin = f[0] >> 7, op = f[0] & 15;
    if (f[0] & 0x70 || f[1] & 0x80) { /* reserved bits; a server never masks */
      r->bad = 1;
      return -1;
    }
    uint64_t len = f[1] & 127;
    size_t h = 2;
    if (len == 126) {
      if (r->len - at < 4)
        break;
      len = (uint64_t)f[2] << 8 | f[3];
      h = 4;
    } else if (len == 127) {
      if (r->len - at < 10)
        break;
      len = 0;
      for (int i = 0; i < 8; i++)
        len = len << 8 | f[2 + i];
      h = 10;
    }
    int control = op >= 8;
    if ((op > 2 && op < 8) || op > 10 || (control && (!fin || len > 125)) || len > r->max) {
      r->bad = 1;
      return -1;
    }
    if (r->len - at - h < len)
      break; /* the rest has not come */
    const unsigned char *p = f + h;
    size_t pl = (size_t)len;
    at += h + pl;
    if (control) {
      cb(op, p, pl, ud);
      continue;
    }
    if (op == WS_CONT ? !r->msgOp : r->msgOp) { /* a continuation of nothing, or a new message in the middle of one */
      r->bad = 1;
      return -1;
    }
    if (op != WS_CONT && fin) { /* the usual: whole in one frame */
      cb(op, p, pl, ud);
      continue;
    }
    if (op != WS_CONT) {
      r->msgOp = op;
      r->msgLen = 0;
    }
    if (r->msgLen + pl > r->max || !grow(&r->msg, &r->msgCap, r->msgLen + pl + 1)) {
      r->bad = 1;
      return -1;
    }
    memcpy(r->msg + r->msgLen, p, pl);
    r->msgLen += pl;
    if (fin) {
      int mop = r->msgOp;
      r->msgOp = 0;
      cb(mop, r->msg, r->msgLen, ud);
      r->msgLen = 0;
    }
  }
  if (at) {
    memmove(r->buf, r->buf + at, r->len - at);
    r->len -= at;
  }
  return 0;
}

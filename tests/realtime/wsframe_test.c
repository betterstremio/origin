/* core/wsframe.c: RFC 6455's own examples (the handshake of 1.3, the frames of 5.7), the reader fed in every possible
   split, and the errors it refuses. Run by tests/realtime/run.sh. */
#include "../../src/core/wsframe.c"
#include <assert.h>

static int fails;
static void verdict(const char *what, int ok) {
  printf("  %-60s %s\n", what, ok ? "ok" : "FAIL");
  if (!ok)
    fails++;
}

typedef struct {
  int n, ops[16];
  unsigned char data[16][600];
  size_t len[16];
} Got;
static void collect(int op, const unsigned char *p, size_t n, void *ud) {
  Got *g = ud;
  if (g->n >= 16 || n > sizeof g->data[0])
    return;
  g->ops[g->n] = op;
  memcpy(g->data[g->n], p, n);
  g->len[g->n++] = n;
}
static int feed_split(const unsigned char *d, size_t n, size_t step, Got *g, size_t max) {
  WsReader r;
  ws_reader_init(&r, max);
  int rc = 0;
  memset(g, 0, sizeof *g);
  for (size_t i = 0; i < n && rc == 0; i += step)
    rc = ws_feed(&r, d + i, n - i < step ? n - i : step, collect, g);
  ws_reader_free(&r);
  return rc;
}

int main(void) {
  /* the handshake of RFC 6455 1.3 */
  const unsigned char nonce[16] = { 0x74, 0x68, 0x65, 0x20, 0x73, 0x61, 0x6d, 0x70,
                                    0x6c, 0x65, 0x20, 0x6e, 0x6f, 0x6e, 0x63, 0x65 };
  char key[32], req[512];
  size_t rn = ws_request(req, sizeof req, "server.example.com", "/chat", nonce, NULL, key);
  verdict("the key is the RFC's", !strcmp(key, "dGhlIHNhbXBsZSBub25jZQ=="));
  verdict("the request names path, host, upgrade and key",
          rn && strstr(req, "GET /chat HTTP/1.1\r\n") && strstr(req, "Host: server.example.com\r\n") &&
              strstr(req, "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n") &&
              strstr(req, "Sec-WebSocket-Version: 13\r\n") && !strcmp(req + rn - 4, "\r\n\r\n"));
  verdict("a request that does not fit gives 0", ws_request(req, 40, "h", "/", nonce, NULL, key) == 0);
  const char *ok = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                   "Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n\r\n\x81\x05Hello";
  size_t okLen = strlen(ok) - 7;
  verdict("the RFC's answer is accepted, its length excludes the first frame",
          ws_check_response(ok, strlen(ok), key) == (int)okLen);
  verdict("half an answer asks for more", ws_check_response(ok, okLen - 5, key) == 0);
  const char *wrong =
      "HTTP/1.1 101 x\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: AAAA\r\n\r\n";
  verdict("a wrong accept is refused", ws_check_response(wrong, strlen(wrong), key) == -1);
  const char *plain = "HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n";
  verdict("a 200 is refused", ws_check_response(plain, strlen(plain), key) == -1);
  const char *lower = "HTTP/1.1 101 Switching Protocols\r\nupgrade: WebSocket\r\nconnection: keep-alive, Upgrade\r\n"
                      "sec-websocket-accept:  s3pPLMBiTxaQ9kYGzzhZRbK+xOo= \r\n\r\n";
  verdict("header names in any case, a Connection list and spaces", ws_check_response(lower, strlen(lower), key) > 0);
  const char *noUp =
      "HTTP/1.1 101 x\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n\r\n";
  verdict("no Upgrade header is refused", ws_check_response(noUp, strlen(noUp), key) == -1);

  /* the address */
  int tls;
  char hp[64], base[96], path[160];
  verdict("wss with a query", ws_url_parse("wss://abc.supabase.co/realtime/v1/websocket?apikey=k&vsn=1.0.0", &tls, hp,
                                           sizeof hp, base, sizeof base, path, sizeof path) &&
                                  tls == 1 && !strcmp(hp, "abc.supabase.co") &&
                                  !strcmp(base, "https://abc.supabase.co/") &&
                                  !strcmp(path, "/realtime/v1/websocket?apikey=k&vsn=1.0.0"));
  verdict("ws with a port and no path",
          ws_url_parse("ws://127.0.0.1:8080", &tls, hp, sizeof hp, base, sizeof base, path, sizeof path) && tls == 0 &&
              !strcmp(hp, "127.0.0.1:8080") && !strcmp(base, "http://127.0.0.1:8080/") && !strcmp(path, "/"));
  verdict("a query with no path",
          ws_url_parse("wss://h?a=1", &tls, hp, sizeof hp, base, sizeof base, path, sizeof path) &&
              !strcmp(path, "/?a=1"));
  verdict("http, file and credentials are refused",
          !ws_url_parse("http://h/", &tls, hp, sizeof hp, base, sizeof base, path, sizeof path) &&
              !ws_url_parse("file:///etc/passwd", &tls, hp, sizeof hp, base, sizeof base, path, sizeof path) &&
              !ws_url_parse("wss://u:p@h/", &tls, hp, sizeof hp, base, sizeof base, path, sizeof path));

  /* frames out: RFC 5.7's masked "Hello" */
  const unsigned char mask[4] = { 0x37, 0xfa, 0x21, 0x3d };
  unsigned char out[700];
  const unsigned char want[] = { 0x81, 0x85, 0x37, 0xfa, 0x21, 0x3d, 0x7f, 0x9f, 0x4d, 0x51, 0x58 };
  size_t k = ws_encode(out, sizeof out, WS_TEXT, "Hello", 5, mask);
  verdict("a masked text frame is the RFC's bytes", k == sizeof want && !memcmp(out, want, k));
  char big[300];
  memset(big, 'x', sizeof big);
  k = ws_encode(out, sizeof out, WS_TEXT, big, 300, mask);
  verdict("300 bytes: 16-bit length, 4 + 4 + 300", k == 308 && out[1] == (0x80 | 126) && out[2] == 1 && out[3] == 44);
  char huge[70000];
  memset(huge, 'y', sizeof huge);
  unsigned char *o2 = malloc(sizeof huge + 20);
  k = ws_encode(o2, sizeof huge + 20, WS_TEXT, huge, sizeof huge, mask);
  verdict("70000 bytes: 64-bit length", k == sizeof huge + 14 && o2[1] == (0x80 | 127) && o2[9] == (70000 & 255));
  free(o2);
  verdict("a ping over 125 bytes is refused", ws_encode(out, sizeof out, WS_PING, big, 126, mask) == 0);
  verdict("a frame that does not fit is refused", ws_encode(out, 8, WS_TEXT, "Hello", 5, mask) == 0);
  k = ws_encode(out, sizeof out, WS_TEXT, "Hello", 5, mask);
  int same = 1;
  for (int i = 0; i < 5; i++)
    same &= (out[6 + i] ^ mask[i & 3]) == "Hello"[i];
  verdict("the payload XOR the mask is the text", same && k == 11);

  /* frames in: RFC 5.7's unmasked frames, in every split of the bytes */
  Got g;
  const unsigned char hello[] = { 0x81, 0x05, 0x48, 0x65, 0x6c, 0x6c, 0x6f };
  int allOk = 1;
  for (size_t step = 1; step <= sizeof hello; step++)
    allOk &= feed_split(hello, sizeof hello, step, &g, 1000) == 0 && g.n == 1 && g.ops[0] == WS_TEXT && g.len[0] == 5 &&
             !memcmp(g.data[0], "Hello", 5);
  verdict("an unmasked \"Hello\" in every split", allOk);
  const unsigned char frag[] = { 0x01, 0x03, 0x48, 0x65, 0x6c, 0x80, 0x02, 0x6c, 0x6f };
  allOk = 1;
  for (size_t step = 1; step <= sizeof frag; step++)
    allOk &= feed_split(frag, sizeof frag, step, &g, 1000) == 0 && g.n == 1 && g.ops[0] == WS_TEXT && g.len[0] == 5 &&
             !memcmp(g.data[0], "Hello", 5);
  verdict("a fragmented \"Hel\" + \"lo\" joined, in every split", allOk);
  const unsigned char mixed[] = { 0x01, 0x03, 0x48, 0x65, 0x6c, 0x89, 0x05, 0x48,
                                  0x65, 0x6c, 0x6c, 0x6f, 0x80, 0x02, 0x6c, 0x6f };
  allOk = feed_split(mixed, sizeof mixed, 3, &g, 1000) == 0 && g.n == 2 && g.ops[0] == WS_PING && g.len[0] == 5 &&
          g.ops[1] == WS_TEXT && g.len[1] == 5 && !memcmp(g.data[1], "Hello", 5);
  verdict("a ping between fragments is answered apart", allOk);
  unsigned char long256[4 + 256];
  long256[0] = 0x82;
  long256[1] = 126;
  long256[2] = 1;
  long256[3] = 0;
  memset(long256 + 4, 7, 256);
  verdict("a 256-byte binary frame", feed_split(long256, sizeof long256, 5, &g, 1000) == 0 && g.n == 1 &&
                                         g.ops[0] == WS_BINARY && g.len[0] == 256);
  const unsigned char two[] = { 0x81, 0x01, 'a', 0x81, 0x01, 'b', 0x88, 0x02, 0x03, 0xe8 };
  verdict("several frames in one read, and a close with its code",
          feed_split(two, sizeof two, 100, &g, 1000) == 0 && g.n == 3 && g.data[0][0] == 'a' && g.data[1][0] == 'b' &&
              g.ops[2] == WS_CLOSE && g.len[2] == 2 && g.data[2][0] == 0x03 && g.data[2][1] == 0xe8);
  const unsigned char empty[] = { 0x81, 0x00 };
  verdict("an empty text message", feed_split(empty, 2, 1, &g, 1000) == 0 && g.n == 1 && g.len[0] == 0);

  /* what it refuses */
  const unsigned char masked[] = { 0x81, 0x85, 0x37, 0xfa, 0x21, 0x3d, 0x7f, 0x9f, 0x4d, 0x51, 0x58 };
  verdict("a masked frame from the server", feed_split(masked, sizeof masked, 100, &g, 1000) == -1);
  const unsigned char rsv[] = { 0xc1, 0x01, 'a' };
  verdict("a reserved bit", feed_split(rsv, sizeof rsv, 100, &g, 1000) == -1);
  const unsigned char op3[] = { 0x83, 0x00 };
  verdict("an unknown opcode", feed_split(op3, sizeof op3, 100, &g, 1000) == -1);
  const unsigned char finless[] = { 0x09, 0x00 };
  verdict("a ping in pieces", feed_split(finless, sizeof finless, 100, &g, 1000) == -1);
  const unsigned char cont[] = { 0x80, 0x01, 'a' };
  verdict("a continuation of nothing", feed_split(cont, sizeof cont, 100, &g, 1000) == -1);
  const unsigned char twice[] = { 0x01, 0x01, 'a', 0x01, 0x01, 'b' };
  verdict("a new message inside an open one", feed_split(twice, sizeof twice, 100, &g, 1000) == -1);
  verdict("a message over the limit (one frame)", feed_split(long256, sizeof long256, 100, &g, 100) == -1);
  const unsigned char fragBig[] = { 0x01, 0x03, 'a', 'b', 'c', 0x80, 0x03, 'd', 'e', 'f' };
  verdict("a message over the limit (joined)", feed_split(fragBig, sizeof fragBig, 100, &g, 5) == -1);
  const unsigned char len64[] = { 0x82, 127, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
  verdict("a length of 2^64 - 1 is refused before anything is kept",
          feed_split(len64, sizeof len64, 100, &g, 1000) == -1);
  WsReader r;
  ws_reader_init(&r, 1000);
  ws_feed(&r, op3, sizeof op3, collect, &g);
  verdict("after an error nothing more is read", ws_feed(&r, hello, sizeof hello, collect, &g) == -1);
  ws_reader_free(&r);

  /* random bytes never crash it (the sanitizers are the judge) */
  srand(7);
  for (int round = 0; round < 2000; round++) {
    unsigned char junk[200];
    for (size_t i = 0; i < sizeof junk; i++)
      junk[i] = (unsigned char)(rand() % 3 == 0 ? rand() : "\x81\x01\x00\x7e\x80\x89\x02"[rand() % 7]);
    feed_split(junk, sizeof junk, 1 + (size_t)(rand() % 40), &g, 300);
  }
  verdict("random bytes in random splits", 1);
  printf(fails ? "%d FAILED\n" : "ALL OK\n", fails);
  return fails != 0;
}

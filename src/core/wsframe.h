/* WebSocket (RFC 6455) as a client, with no socket and no clock in it: the opening request and the check of its answer,
   frames made for sending (always masked) and a reader that is fed whatever bytes came and hands back whole messages.
   The bytes themselves travel over libcurl's connect-only mode (net_ws_* in net.h), which works with any libcurl that
   can connect (a TV's system one, with no WebSocket support of its own) and brings the TLS. Pure: tests/realtime. */
#ifndef SB_WSFRAME_H
#define SB_WSFRAME_H
#include <stddef.h>

enum { WS_CONT = 0, WS_TEXT = 1, WS_BINARY = 2, WS_CLOSE = 8, WS_PING = 9, WS_PONG = 10 };

/* SHA-1 and base64 (also the Cast receiver's handshake). out of b64 needs 4 * ((n + 2) / 3) + 1 bytes */
void ws_sha1(const unsigned char *msg, size_t len, unsigned char out[20]);
void ws_b64(const unsigned char *in, int n, char *out);

/* A ws:// or wss:// address split: tls (wss), hostport (the Host header's value: "host" or "host:port", as written),
   base (the address of the host alone for libcurl, "https://host:port/": wss becomes https and ws http) and the path
   with its query ("/" when none). 1 ok, 0 when it is not a WebSocket address or does not fit. */
int ws_url_parse(const char *url, int *tls, char *hostport, size_t hcap, char *base, size_t bcap, char *path,
                 size_t pcap);

/* The opening GET: host (with ":port" when it is not the scheme's own), path with its query, a 16-byte nonce (random),
   the User-Agent or NULL. key gets the Sec-WebSocket-Key (at least 32 bytes). Returns the request's length, or 0 when
   it does not fit in cap. */
size_t ws_request(char *out, size_t cap, const char *host, const char *path, const unsigned char nonce[16],
                  const char *userAgent, char key[32]);
/* The answer's headers in buf (n bytes so far): 0 when the blank line has not come yet, -1 when it is not a valid
   "101 Switching Protocols" for this key, else the length of the headers, after which frames follow (some of them may
   be in buf already) */
int ws_check_response(const char *buf, size_t n, const char *key);

/* One frame ready to send: the 4-byte mask is applied to the payload. Returns the frame's length, 0 when it does not
   fit in cap (header up to 14 bytes, then n). Control frames carry up to 125 bytes (more gives 0). */
size_t ws_encode(unsigned char *out, size_t cap, int op, const void *payload, size_t n, const unsigned char mask[4]);

/* The reader. Whole messages come out of ws_feed through the callback: a text or binary message (its fragments joined),
   a ping, a pong, a close (payload: status code and reason). A message over max bytes, a reserved bit, an unknown
   opcode, a masked frame from the server and a fragmented control frame are errors (-1). */
typedef void (*WsMsgCb)(int op, const unsigned char *payload, size_t n, void *ud);
typedef struct {
  unsigned char *buf; /* bytes of a frame not whole yet, or of a message in pieces */
  size_t len, cap, max;
  unsigned char *msg; /* a data message being joined */
  size_t msgLen, msgCap;
  int msgOp; /* its opcode, 0 when none is open */
  int bad; /* an error was seen: nothing more is read */
} WsReader;
void ws_reader_init(WsReader *r, size_t maxMessage);
void ws_reader_free(WsReader *r);
/* 0 ok, -1 an error (or out of memory): the connection is to be closed */
int ws_feed(WsReader *r, const unsigned char *data, size_t n, WsMsgCb cb, void *ud);
#endif

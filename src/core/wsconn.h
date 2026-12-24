/* One WebSocket connection at a time, for the Watch Together's Realtime channel. Its own thread makes the connection
   (net_ws_*: libcurl, TLS included), does the Upgrade (core/wsframe.h), then reads and writes frames; the main thread
   never waits for the network: it queues text to send and collects what happened from wsconn_poll. Answers the server's
   ping and close itself. After wsconn_close nothing more is delivered for that connection. */
#ifndef SB_WSCONN_H
#define SB_WSCONN_H
#include <stddef.h>

enum { WSC_OPEN = 1, WSC_TEXT, WSC_CLOSED };
/* text: NUL-terminated, valid during the call (WSC_TEXT only) */
typedef void (*WsConnCb)(int ev, const char *text, size_t n, void *ud);

int wsconn_supported(void); /* libcurl can do it here (net_ws_supported) */
/* ws:// or wss:// address; a connection already there is dropped first. 0 when it cannot start. WSC_OPEN comes once the
   Upgrade is answered, WSC_CLOSED when it ended or never came up. */
int wsconn_connect(const char *url);
int wsconn_send(const char *text); /* queued (a copy); 0 when there is no open connection or too much waits */
void wsconn_close(void); /* a close frame is sent, best effort */
void wsconn_poll(WsConnCb cb, void *ud); /* main thread */
#endif

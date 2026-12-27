/* The phone pages: a tiny HTTP server on the TV's network address, port 8099 (or the next free one), only while a
   screen has asked for it (15 min after the last ask, or the last visit of a phone, it goes away). It serves only a few
   pages behind a random token: the search page (what is typed reaches the app), the TMDB key page, the Trakt id page
   and the Live TV playlists page. It runs on its own thread; everything here is for the main thread. */
#ifndef SB_HTTPD_H
#define SB_HTTPD_H
#include <stddef.h>

#define HTTPD_PORT 8099
#define HTTPD_PORTS 8 /* tried one after the other from that one, when another program has it */

/* on (or kept on) for 15 more minutes; the pages take the app's current language. 0 = every port is taken */
int httpd_start(void);
/* every frame while a code is on the screen: it works for as long as it can be scanned */
void httpd_hold(void);
/* the address to put in a QR: "http://<LAN IP>:<port>/t/<token><suffix>" (suffix "", "/tmdb", "/trakt");
   0 (and "") when the TV has no network address. Starts the server. */
int httpd_url(const char *suffix, char *out, size_t cap);
/* "Logs over the network" on / off (main thread, at launch and when the setting changes): on, the server stays up with
   no idle end and GET /t/<token>/logs answers with the scrubbed log; off, that path is a 404 and the usual idle end
   applies */
void httpd_net_logs(int on);
/* the address as shown under a code, the token hidden ("/t/••••") */
void httpd_url_shown(const char *url, char *out, size_t cap);
/* text typed on the phone: the latest sequence number; when it is past `since`, the text (at most 80
   characters) is copied out */
int httpd_typed(int since, char *out, size_t cap);
/* how many times a code has been opened on a phone (the pages, not what they send): a
   screen keeps the count from when it showed its code, a higher one = scanned */
unsigned httpd_hits(void);
/* the key page's "Save": called on the server thread with the key as typed; 1 = TMDB accepted it and it is
   kept, 0 = refused, -1 = TMDB did not answer, -2 = local save failed. Set by the TMDB module. */
void httpd_set_key_handler(int (*fn)(const char *key));
/* the Collections page ("/collections"): an export checked and waiting, for the main thread to free; "" = remove them;
 * NULL = nothing */
char *httpd_take_collections(void);
/* what was taken is on the disk (1) or not (0). 1: the phone is told; 0: it is not, it left this for the app's return
 */
int httpd_collections_done(int saved);
void httpd_collections_there(int there); /* the TV has some already: the page says that they are replaced */
/* the same for the Trakt page's Save (the Trakt module): 1 = Trakt accepted the client id */
void httpd_set_trakt_handler(int (*fn)(const char *key));
/* the Live TV playlists page's Save ("/iptv"): called on the server thread with what the page sent
   ("m3u\n<name>\n<link>" or "xtream\n<name>\n<server>\n<user>\n<password>"); 1 = taken, 0 = not a playlist or a
   login, -2 = no room for another */
void httpd_set_iptv_handler(int (*fn)(const char *body));
#endif

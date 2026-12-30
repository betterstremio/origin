/* "Play in lower quality": a source that is too much for this device, made smaller by something that can. A TV cannot
   convert a film as it plays, so there are two ways and no more:
   - LOW_LIST: the source is an HLS list with several qualities. The local proxy (core/hproxy.c) gives the player the
     same list without the ones above a bit rate, so whichever player this is (mpv, Media3, a TV's own) takes a lower
   one;
   - LOW_SERVER: the viewer's own Stremio server (Settings > Keys > Streaming server) converts it as it plays:
     /hlsv2/<id>/master.m3u8?mediaURL=..., as Stremio's own apps ask it (stremio-video, withStreamingServer.js). The
   film's address can hold a key: it goes to that server alone, whose own address is checked by lan_endpoint. Pure, with
   no state: tests/lowq */
#ifndef SB_LOWQ_H
#define SB_LOWQ_H
#include <stddef.h>
enum { LOW_NONE, LOW_LIST, LOW_SERVER };

/* the source is one a server on the home network can read: an http(s) link that is not an address of this device itself
   (the server would look for that on itself), or a torrent. The server reads no live channel: the caller's part */
int lowq_takes(const char *url);
/* the address the server is to read, in out: the link itself, through the server's own /proxy/ when the stream needs
   request or answer headers (lines "Name: value"), or a torrent as the server serves it. 0: it cannot */
int lowq_server_media(const char *server, const char *url, const char *hdrs, const char *rhdrs, char *out, size_t cap);
/* the converted film's list: H.264 of at most width pixels and AAC in two channels, which every device here plays. id
   names the conversion on the server. 0: no server, or the address does not fit in out */
int lowq_server_url(const char *server, const char *id, const char *media, int width, char *out, size_t cap);
/* the server's /settings, asked before it is told what to play: it answers as a Stremio server does. An address that
   another device has taken since gets nothing of the film */
int lowq_is_server(const char *body);
/* the width to ask for. After a failure 1080p, however large the source was (another format is what helps), or 720p on
   a screen no larger; a film that plays, but too heavily, goes one step down from what it is. was: the width the server
   makes now, 0 none; res, panel: 2160, 1080, 720..., 0 not known */
int lowq_width(int was, int res, int panel, int failed);

/* an HLS list of qualities: the bit rate of the best one below was (0: below the best of all) no taller than maxH, or
   of the best one below was when all are taller; its height in *h (0 not said). 0: there is none, or it is no such list
 */
long lowq_list_lower(const char *body, size_t n, long was, int maxH, int *h);
/* the qualities above bw taken out of the list, in place: its new length. Everything else stays; a list that would be
   left with none, or that lists no qualities, stays whole */
size_t lowq_list_cut(char *body, size_t n, long bw);

/* what follows when a source did not play for being too much. other: 0 no other source was found, 1 one in another
   language, 2 one in the wanted language (or no language is wanted); can: it can be played in lower quality; byItself:
   Settings > Playback says so. The wanted language comes first, then the whole film before a page with a question */
typedef enum { LOWQ_OTHER, LOWQ_LOWER, LOWQ_ASK } LowqStep;
LowqStep lowq_step(int other, int can, int byItself);
#endif

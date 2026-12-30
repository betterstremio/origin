/* Live TV from a playlist the viewer gives: an M3U file (#EXTM3U / #EXTINF lines, each followed by the channel's
   address), or an Xtream Codes login, which is the same M3U under a fixed address. The parts here touch nothing but
   memory (no store, no network, no screen), so tests/iptv builds them alone. core/iptv_lists.c keeps the playlists and
   fetches them. */
#ifndef SB_IPTV_H
#define SB_IPTV_H
#include <stddef.h>
#include <stdint.h>

#define IPTV_MAX_CHANNELS 20000 /* a playlist keeps this many channels; the rest is dropped (truncated) */
#define IPTV_MAX_BYTES (16u * 1024 * 1024) /* and reads this much of its text */
#define IPTV_MAX_ARENA (12u * 1024 * 1024) /* the names, logos and addresses kept for all of them */
#define IPTV_MAX_GROUPS 500 /* the categories (group-title) told apart; later new ones count as no category */
#define IPTV_URL_MAX 4000 /* a longer address is left out (a stream's address is kept in 4096 bytes) */
#define IPTV_ID_MAX 28 /* "iptv:" + 8 + ":" + 12, and the end */
#define IPTV_LIST_ID_LEN 8
#define IPTV_MAX_KEPT \
  20000 /* the ids remembered for a playlist (IptvKept): 24 characters each in the file of playlists */

typedef struct {
  unsigned name, logo, url, tvgid, hdrs; /* where the texts begin in the list's arena (0: none) */
  unsigned short group; /* its category's place in the list's groups */
  char id[IPTV_ID_MAX];
} IptvChan;

typedef struct {
  IptvChan *ch;
  int n;
  char *arena; /* every text, NUL ended, one after the other */
  size_t arenaLen;
  unsigned *groupName; /* per category: where its name begins in the arena ("" for channels with none) */
  int *groupCount;
  int ngroups;
  int skipped; /* entries left out: an address that is not http or https, or none */
  int truncated; /* a cap above was reached: this is the start of a larger playlist */
  int *slots; /* iptv_find's table: a channel's place + 1 by its id (0: empty; NULL: no memory, each is looked at) */
  unsigned nslots;
  uint64_t *other; /* iptv_find_other's table, made at its first use */
  int nother, otherTried;
} IptvList;
/* An id that stays with a channel, by the channel's own name, whatever the playlist does around it (48 bits each) */
typedef struct {
  uint64_t name, id;
} IptvKept;

/* The channels of an M3U text. listId: 8 hex digits naming the playlist, in every id made (a playlist's channels never
   share an id with another's). Tolerates a BOM, CRLF or CR line ends, missing attributes, single or double quotes,
   names with commas, and plain address lines with no #EXTINF. A channel's id comes from its tvg-id (else its name), so
   it stays the same when the playlist is fetched again, whatever the order or the address; channels that share a
   tvg-id (HD, FHD, 4K) are told apart by their names. Returns the channels kept,
   0 when the text is no playlist, -1 when memory ran out (out is then empty). Free with iptv_free. */
int iptv_parse(const char *text, size_t len, const char *listId, IptvList *out);
void iptv_free(IptvList *l);
const char *iptv_name(const IptvList *l, int i);
const char *iptv_logo(const IptvList *l, int i);
const char *iptv_url(const IptvList *l, int i);
const char *iptv_tvg_id(const IptvList *l, int i);
/* the User-Agent and the Referer its server wants ("Name: value" lines, "" for none), as playlists for VLC and Kodi say
   it: #EXTVLCOPT, #KODIPROP, "address|User-Agent=...", http-user-agent="..." in the #EXTINF line */
const char *iptv_headers(const IptvList *l, int i);
const char *iptv_group(const IptvList *l, int i); /* "" when it has none */
const char *iptv_group_name(const IptvList *l, int g);
int iptv_find(const IptvList *l, const char *id); /* the channel's place, or -1 */
/* The ids in used (their last 48 bits: the viewer's favourites, numbers, order, My List) go on meaning the channels
   they meant in was, the playlist as it was before this one (NULL: this is the only copy there is; ids of older
   versions are then read as those gave them). Channels are matched by their tvg-id and name; what must be remembered
   for that is added to kept, and l's ids are made again. The entries added */
int iptv_keep_ids(const IptvList *was, IptvList *l, const uint64_t *used, int nused, IptvKept **kept, int *nkept);
/* a channel no id of l names: by the id it had while its tvg-id was its alone (or was not), or in an older version */
int iptv_find_other(IptvList *l, const char *id, const IptvKept *kept, int nkept);
int iptv_is_id(const char *id); /* "iptv:..." */
/* the list part of a channel id ("iptv:<list>:<channel>"): 1 and the 8 digits in out[9], or 0 */
int iptv_id_list(const char *id, char out[IPTV_LIST_ID_LEN + 1]);

/* An Xtream Codes login as the M3U address of its live channels:
     <scheme>://<host>[:port]/get.php?username=U&password=P&type=m3u_plus&output=ts
   server: "host", "host:port", "http://host:port", "https://host/" (a path after the host is dropped; none given:
   http). The name and password are percent-encoded. 1 and the address in out, 0 when the server, name or password is
   empty or unusable, or out is too small. */
int iptv_xtream_url(const char *server, const char *user, const char *pass, char *out, size_t cap);
/* An address worth fetching as a playlist: http or https, a host, no spaces or control characters; at most IPTV_URL_MAX
 * long. */
int iptv_url_ok(const char *url);
/* A name to show for an address: its host. Never a name, password or query. */
void iptv_url_label(const char *url, char *out, size_t cap);
#endif

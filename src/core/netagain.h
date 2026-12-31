#pragma once
/* When FFmpeg's reader may connect again after the end of an answer that did not say its length (its option
   reconnect_streamed). A live transport stream needs it: there the end is a dropped connection. The playlist of an HLS
   channel must not have it: it is a short text whose end is its end, many servers send it without its length, and the
   reader then asks for it over and over and the channel never starts (#1034). The address does not always tell the two
   apart, so a load that connects again is watched, and is started once more without it when it reads a playlist.
   Pure rules, tested in tests/netagain */
#include <stdlib.h>
#include <string.h>
#define NET_AGAIN_SHORT 262144 /* bytes: an answer that ended before this was a text, not a stream */

/* the address is a playlist's by its name */
static inline int net_again_named_list(const char *u) {
  return u && strstr(u, ".m3u8") != NULL;
}
/* what the player says it opened is read through a playlist (mpv's "file-format") */
static inline int net_again_list(const char *format) {
  return format && (!strcmp(format, "hls") || !strcmp(format, "dash"));
}
/* the reader's line says that it asks again for a short answer it had read to its end:
   "http: Will reconnect at 1413 in 0 second(s), error=End of file." (over https, or in chunks), or "Input/output error"
   (http, a closed connection). Any other error is a connection that broke: it is right to connect again */
static inline int net_again_short(const char *line) {
  static const char at[] = "Will reconnect at ";
  const char *p = line ? strstr(line, at) : NULL;
  if (!p)
    return 0;
  char *end;
  unsigned long long n = strtoull(p + sizeof at - 1, &end, 10);
  return n > 0 && n < NET_AGAIN_SHORT &&
         (strstr(end, "error=End of file") != NULL || strstr(end, "error=Input/output error") != NULL);
}

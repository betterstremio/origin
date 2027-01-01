/* The JSON the TV's media service is asked to load a stream in. The address comes from an add-on or a playlist, so it
   is written as a JSON string: a quote, a backslash or a control character in it must not end the string or add keys
   of its own. Kept apart from video_webos.c so tests/webos-load can build it on a desktop. */
#ifndef SB_WEBOS_LOADJSON_H
#define SB_WEBOS_LOADJSON_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* How many seconds of a film LG's player may hold ahead, from the memory the TV can still give (MemAvailable, MB; -1
   when unknown). Left to itself the player holds 2 to 3 s, and a debrid server slowing down for a moment, or the first
   read after a seek, stops a 4K remux; 20 s rides that out (#1014). The player keeps those seconds in memory, so a
   90 Mb/s remux is the one to size for: 20 s of it is about 230 MB, 10 s about 115 MB. 0: the player's own buffer. */
#define WEBOS_BUF_PRE_S 4 /* it starts after this much (LG ignores less than 3) */
#define WEBOS_BUF_MIN_S 2 /* and reads again below this */
static int webos_buffer_max_s(int freeMb) {
  return freeMb >= 500 ? 20 : freeMb >= 300 ? 10 : 0;
}

/* malloc'd, or NULL when memory is short. startOpt is a ready JSON fragment ("" or ends in a comma). A list of pieces
   (HLS) is loaded as one, as LG's own video plugin does: without that webOS 25 loses the pieces' times and never
   starts. bufMaxS: the seconds the player may hold (webos_buffer_max_s), 0 for its own buffer. */
static char *webos_load_json(const char *startOpt, const char *appId, const char *windowId, const char *url,
                             int bufMaxS) {
  const char *kind = strstr(url, ".m3u8") ? "\"mediaTransportType\":\"HLS\"," : "";
  size_t cap = 6 * strlen(url) + strlen(startOpt) + strlen(appId) + strlen(windowId) + 352; /* \u00XX: 6 for 1 */
  char *out = malloc(cap);
  if (!out)
    return NULL;
  char buf[128] = "\"userBufferCtrl\":false";
  if (bufMaxS > 0)
    snprintf(buf, sizeof buf,
             "\"userBufferCtrl\":true,\"preBufferTime\":%d,\"bufferingMinTime\":%d,\"bufferingMaxTime\":%d",
             WEBOS_BUF_PRE_S, WEBOS_BUF_MIN_S, bufMaxS < WEBOS_BUF_PRE_S ? WEBOS_BUF_PRE_S : bufMaxS);
  size_t n = (size_t)snprintf(out, cap,
                              "{\"payload\":{%s\"option\":{%s\"useSeekableRanges\":true,\"appId\":\"%s\","
                              "\"bufferControl\":{%s},\"windowId\":\"%s\"}},\"uri\":\"",
                              kind, startOpt, appId, buf, windowId);
  for (const unsigned char *p = (const unsigned char *)url; *p; p++) {
    if (*p == '"' || *p == '\\') {
      out[n++] = '\\';
      out[n++] = (char)*p;
    } else if (*p < 0x20)
      n += (size_t)snprintf(out + n, 7, "\\u%04x", *p);
    else
      out[n++] = (char)*p;
  }
  memcpy(out + n, "\",\"type\":\"media\"}", 18); /* with its NUL */
  return out;
}
#endif

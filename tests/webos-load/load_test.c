/* The webOS load request (src/platform/webos/loadjson.h): whatever the stream's address holds, the JSON stays valid and
   carries the address back unchanged, with no key of an address's own. */
#include "cJSON.h"
#include "loadjson.h"
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c, ...)                              \
  do {                                             \
    if (!(c)) {                                    \
      fails++;                                     \
      fprintf(stderr, "FAIL line %d: ", __LINE__); \
      fprintf(stderr, __VA_ARGS__);                \
      fputc('\n', stderr);                         \
    }                                              \
  } while (0)

static void round_trip_buf(const char *start, const char *url, int bufMax) {
  char *out = webos_load_json(start, "io.test.app", "window_id_dummy", url, bufMax);
  CHECK(out != NULL, "no output for %s", url);
  if (!out)
    return;
  cJSON *j = cJSON_Parse(out);
  CHECK(j != NULL, "invalid JSON for a url of %zu bytes: %s", strlen(url), out);
  if (j) {
    const cJSON *u = cJSON_GetObjectItemCaseSensitive(j, "uri");
    CHECK(cJSON_IsString(u) && !strcmp(u->valuestring, url), "address changed: %s", out);
    const cJSON *t = cJSON_GetObjectItemCaseSensitive(j, "type");
    CHECK(cJSON_IsString(t) && !strcmp(t->valuestring, "media"), "type lost: %s", out);
    CHECK(cJSON_GetArraySize(j) == 3, "%d keys, want payload, uri and type: %s", cJSON_GetArraySize(j), out);
    const cJSON *o = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(j, "payload"), "option");
    const cJSON *a = cJSON_GetObjectItemCaseSensitive(o, "appId"), *w = cJSON_GetObjectItemCaseSensitive(o, "windowId");
    CHECK(cJSON_IsString(a) && !strcmp(a->valuestring, "io.test.app"), "appId: %s", out);
    CHECK(cJSON_IsString(w) && !strcmp(w->valuestring, "window_id_dummy"), "windowId: %s", out);
    const cJSON *k =
        cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(j, "payload"), "mediaTransportType");
    CHECK(strstr(url, ".m3u8") ? cJSON_IsString(k) && !strcmp(k->valuestring, "HLS") : !k, "transport: %s", out);
    if (start[0])
      CHECK(cJSON_GetObjectItemCaseSensitive(o, "transmission") != NULL, "start option lost: %s", out);
    const cJSON *b = cJSON_GetObjectItemCaseSensitive(o, "bufferControl");
    const cJSON *bu = cJSON_GetObjectItemCaseSensitive(b, "userBufferCtrl");
    const cJSON *bp = cJSON_GetObjectItemCaseSensitive(b, "preBufferTime");
    const cJSON *bn = cJSON_GetObjectItemCaseSensitive(b, "bufferingMinTime");
    const cJSON *bx = cJSON_GetObjectItemCaseSensitive(b, "bufferingMaxTime");
    if (bufMax > 0)
      CHECK(cJSON_IsTrue(bu) && cJSON_IsNumber(bp) && bp->valueint == 4 && cJSON_IsNumber(bn) && bn->valueint == 2 &&
                cJSON_IsNumber(bx) && bx->valueint == (bufMax < 4 ? 4 : bufMax),
            "bufferControl for %d s: %s", bufMax, out);
    else
      CHECK(cJSON_IsFalse(bu) && cJSON_GetArraySize(b) == 1, "the player's own buffer: %s", out);
    cJSON_Delete(j);
  }
  free(out);
}

static void round_trip(const char *start, const char *url) {
  round_trip_buf(start, url, 0);
  round_trip_buf(start, url, 20);
}

int main(void) {
  CHECK(webos_buffer_max_s(-1) == 0, "memory unknown: the player's own");
  CHECK(webos_buffer_max_s(299) == 0, "299 MB free");
  CHECK(webos_buffer_max_s(300) == 10, "300 MB free");
  CHECK(webos_buffer_max_s(499) == 10, "499 MB free");
  CHECK(webos_buffer_max_s(500) == 20, "500 MB free");
  CHECK(webos_buffer_max_s(4000) == 20, "4000 MB free");
  round_trip_buf("", "http://h/a.mkv", 2);
  round_trip("", "http://127.0.0.1:11470/hlsv2/abc/master.m3u8");
  round_trip("\"transmission\":{\"playTime\":{\"start\":65000}},", "https://host.example/a%20b.mkv?x=1&y=2");
  round_trip("", "http://h/Movie \"Title\".mkv");
  round_trip("", "http://h/back\\slash");
  round_trip("", "http://h/\",\"type\":\"other\",\"uri\":\"file:///etc/passwd");
  round_trip("", "http://h/line\nbreak\ttab\x01\x1f.mkv");
  round_trip("", "http://h/caf\xc3\xa9.mp4");
  round_trip("", "");
  char big[8192];
  memset(big, '"', sizeof big - 1);
  big[sizeof big - 1] = 0;
  round_trip("", big);
  memset(big, 0x01, sizeof big - 1);
  round_trip("", big);
  if (fails) {
    fprintf(stderr, "%d failed\n", fails);
    return 1;
  }
  puts("webos load json: ok");
  return 0;
}

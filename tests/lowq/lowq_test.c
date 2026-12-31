/* "Play in lower quality" (core/lowq.c). Built and run by tests/lowq/run.sh */
#undef NDEBUG
#include "core/lowq.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HASH "0123456789abcdef0123456789abcdef01234567"
#define LAN "192.168.1.3"
static char out[4096];

static void what_a_server_can_read(void) {
  assert(lowq_takes("https://cdn.example/f/4k.mkv?token=a"));
  assert(lowq_takes("http://user:pw@cdn.example:8080/f.mkv"));
  assert(lowq_takes("http://192.168.1.9:32400/f.mkv")); /* (a media server at home) */
  assert(lowq_takes("http://1080p.example/f.mkv"));
  assert(lowq_takes("p2p://" HASH "/0"));
  /* this device's own addresses: Usenet, a download, a local addon. The server would look for them on itself */
  assert(!lowq_takes("http://127.0.0.1:11471/n/1"));
  assert(!lowq_takes("http://a@127.0.0.1/n/1"));
  assert(!lowq_takes("http://127.0.0.1@localhost/n/1"));
  assert(!lowq_takes("http://LOCALHOST:1/x"));
  assert(!lowq_takes("http://localhost./x"));
  assert(!lowq_takes("http://a.localhost/x"));
  assert(!lowq_takes("http://[::1]:80/x"));
  assert(!lowq_takes("http://[::ffff:127.0.0.1]/x"));
  assert(!lowq_takes("http://0.0.0.0/x"));
  assert(!lowq_takes("http://0/x"));
  assert(!lowq_takes("http://2130706433/x")); /* (127.0.0.1 as one number) */
  assert(!lowq_takes("http:///x"));
  assert(!lowq_takes("http://:80/x"));
  assert(!lowq_takes("http://cdn.example/a b"));
  assert(!lowq_takes("http://cdn.example/a\r\nX: 1"));
  assert(!lowq_takes("file:///etc/passwd"));
  assert(!lowq_takes("yt://abc"));
  assert(!lowq_takes("p2p://short/0"));
  assert(!lowq_takes(""));
}
static void what_the_server_is_asked(void) {
  char m[4096];
  assert(lowq_server_media(LAN, "https://cdn.example/f.mkv?k=a%20b&x=1#t", "", NULL, m, sizeof m));
  assert(!strcmp(m, "https://cdn.example/f.mkv?k=a%20b&x=1#t"));
  assert(lowq_server_url(LAN, "0a1b", m, 1920, out, sizeof out));
  assert(!strcmp(out,
                 "http://192.168.1.3:11470/hlsv2/0a1b/master.m3u8?mediaURL=https%3A%2F%2Fcdn.example%2Ff.mkv%3Fk%3D"
                 "a%2520b%26x%3D1%23t&forceTranscoding=1&videoCodecs=h264&audioCodecs=aac&maxAudioChannels=2&"
                 "maxWidth=1920"));
  /* a stream with headers of its own is read through the same server's /proxy/ */
  assert(lowq_server_media("10.0.0.2:8000", "https://cdn.example:444/a/f.mkv?k=1#t",
                           "Referer: https://site.example/\nX-A:b c\n", "Content-Type: video/mp4", m, sizeof m));
  assert(!strcmp(m,
                 "http://10.0.0.2:8000/proxy/d=https%3A%2F%2Fcdn.example%3A444&h=Referer%3Ahttps%3A%2F%2Fsite.example"
                 "%2F&h=X-A%3Ab%20c&r=Content-Type%3Avideo%2Fmp4/a/f.mkv?k=1"));
  assert(lowq_server_media("10.0.0.2", "https://cdn.example?k=1", "A: b", "", m, sizeof m));
  assert(!strcmp(m, "http://10.0.0.2:11470/proxy/d=https%3A%2F%2Fcdn.example&h=A%3Ab/?k=1"));
  assert(lowq_server_media(LAN, "p2p://" HASH "/2", "", "", m, sizeof m));
  assert(!strcmp(m, "http://192.168.1.3:11470/" HASH "/2"));
  /* only a server on the home network, as lan_endpoint has it, and only a source it can read */
  assert(!lowq_server_media("8.8.8.8", "https://cdn.example/f.mkv", "", "", m, sizeof m));
  assert(!lowq_server_media("", "https://cdn.example/f.mkv", "", "", m, sizeof m));
  assert(!lowq_server_media(LAN, "http://127.0.0.1/f.mkv", "", "", m, sizeof m));
  assert(!lowq_server_url("evil.example", "0a", "https://cdn.example/f.mkv", 1920, out, sizeof out));
  assert(!lowq_server_url("127.0.0.1", "0a", "https://cdn.example/f.mkv", 1920, out, sizeof out));
  assert(!lowq_server_url(LAN, "0a", "", 1920, out, sizeof out));
  /* never an address cut short */
  assert(lowq_server_url(LAN, "0a", "https://cdn.example/f.mkv", 1280, out, sizeof out));
  size_t whole = strlen(out);
  for (size_t cap = 1; cap <= whole; cap++) {
    char *b = malloc(cap);
    assert(!lowq_server_url(LAN, "0a", "https://cdn.example/f.mkv", 1280, b, cap));
    free(b);
  }
  assert(lowq_server_url(LAN, "0a", "https://cdn.example/f.mkv", 1280, out, whole + 1));
  assert(lowq_is_server("{\"options\":[],\"values\":{\"serverVersion\":\"4.25.2\"},\"baseUrl\":\"x\"}"));
  assert(!lowq_is_server("<html>router</html>"));
  assert(!lowq_is_server(NULL));
}
static void how_large(void) {
  assert(lowq_width(0, 2160, 2160, 1) == 1920);
  assert(lowq_width(0, 1080, 1080, 1) == 1920); /* (it was the format, not the size) */
  assert(lowq_width(0, 2160, 720, 1) == 1280);
  assert(lowq_width(0, 2160, 2160, 0) == 1920);
  assert(lowq_width(0, 1080, 2160, 0) == 1280); /* it plays, but heavily */
  assert(lowq_width(1920, 2160, 2160, 1) == 1280);
}

static const char MASTER[] =
    "#EXTM3U\r\n"
    "#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID=\"a\",NAME=\"Español\",LANGUAGE=\"es\",URI=\"es.m3u8\"\r\n"
    "#EXT-X-STREAM-INF:AVERAGE-BANDWIDTH=9,BANDWIDTH=18000000,RESOLUTION=3840x1600,AUDIO=\"a\"\r\n"
    "uhd.m3u8\r\n"
    "#EXT-X-STREAM-INF:BANDWIDTH=6000000,CODECS=\"avc1,BANDWIDTH=1\",RESOLUTION=1920x800\r\n"
    "# a comment\r\n"
    "fhd.m3u8\r\n"
    "#EXT-X-STREAM-INF:BANDWIDTH=2500000,RESOLUTION=1280x720\r\n"
    "hd.m3u8\r\n"
    "#EXT-X-STREAM-INF:BANDWIDTH=128000,CODECS=\"mp4a.40.2\"\r\n"
    "sound.m3u8\r\n"
    "#EXT-X-I-FRAME-STREAM-INF:BANDWIDTH=9000000,URI=\"i.m3u8\"";
static size_t cut(const char *s, long bw) {
  size_t n = strlen(s);
  char *b = malloc(n); /* (its exact size: a read past the end is caught) */
  memcpy(b, s, n);
  n = lowq_list_cut(b, n, bw);
  memcpy(out, b, n);
  out[n] = 0;
  free(b);
  return n;
}
static void lists(void) {
  int h = -1;
  size_t n = strlen(MASTER);
  assert(lowq_list_lower(MASTER, n, 0, 1080, &h) == 6000000 && h == 1080);
  assert(lowq_list_lower(MASTER, n, 0, 720, &h) == 2500000 && h == 720);
  assert(lowq_list_lower(MASTER, n, 6000000, 1080, &h) == 2500000 && h == 720);
  assert(lowq_list_lower(MASTER, n, 2500000, 1080, &h) == 0); /* never the sound alone */
  assert(lowq_list_lower(MASTER, n, 0, 480, &h) == 6000000); /* none small enough: the next one down */
  static const char NOSIZE[] = "#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=900\na\n#EXT-X-STREAM-INF:BANDWIDTH=300\nb\n";
  assert(lowq_list_lower(NOSIZE, sizeof NOSIZE - 1, 0, 1080, &h) == 300 && h == 0);
  static const char ONE[] = "#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=900,RESOLUTION=3840x2160\na\n";
  assert(!lowq_list_lower(ONE, sizeof ONE - 1, 0, 1080, &h));
  static const char MEDIA[] = "#EXTM3U\n#EXTINF:6,\nseg0.ts\n#EXT-X-ENDLIST\n";
  assert(!lowq_list_lower(MEDIA, sizeof MEDIA - 1, 0, 1080, &h));
  assert(!lowq_list_lower("", 0, 0, 1080, NULL));

  assert(cut(MASTER, 6000000) < n);
  assert(!strstr(out, "uhd.m3u8") && !strstr(out, "18000000") && !strstr(out, "i.m3u8"));
  assert(strstr(out, "es.m3u8") && strstr(out, "fhd.m3u8") && strstr(out, "hd.m3u8") && strstr(out, "sound.m3u8"));
  assert(!strncmp(out, "#EXTM3U\r\n#EXT-X-MEDIA", 21));
  cut(MASTER, 2500000);
  assert(!strstr(out, "fhd.m3u8") && strstr(out, "\nhd.m3u8") && strstr(out, "sound.m3u8"));
  assert(cut(MASTER, 1000) == n && !strcmp(out, MASTER)); /* none would be left */
  assert(cut(MASTER, 0) == n);
  assert(cut(MEDIA, 5) == sizeof MEDIA - 1 && !strcmp(out, MEDIA));
  assert(cut("#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=9\na\n#EXT-X-STREAM-INF:BANDWIDTH=10", 9) > 0);
  assert(!strcmp(out, "#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=9\na\n"));
}
static void what_follows(void) {
  for (int can = 0; can < 2; can++)
    for (int by = 0; by < 2; by++)
      assert(lowq_step(2, can, by) == LOWQ_OTHER); /* a smaller source in the wanted language comes first */
  assert(lowq_step(1, 1, 0) == LOWQ_ASK && lowq_step(1, 1, 1) == LOWQ_LOWER);
  assert(lowq_step(1, 0, 0) == LOWQ_OTHER && lowq_step(1, 0, 1) == LOWQ_OTHER); /* as before */
  assert(lowq_step(0, 1, 0) == LOWQ_ASK && lowq_step(0, 1, 1) == LOWQ_LOWER);
  assert(lowq_step(0, 0, 0) == LOWQ_ASK && lowq_step(0, 0, 1) == LOWQ_ASK); /* the page says what would help */
}
int main(void) {
  what_a_server_can_read();
  what_the_server_is_asked();
  how_large();
  lists();
  what_follows();
  printf("lowq: ok\n");
  return 0;
}

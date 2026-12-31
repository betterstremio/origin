/* When a load may connect again after the end of an answer (src/core/netagain.h). Run by run.sh */
#include "core/netagain.h"
#include <stdio.h>
static int bad;
static void is(const char *what, int got, int want) {
  if (got != want) {
    printf("FAIL %s: %d, not %d\n", what, got, want);
    bad++;
  }
}
int main(void) {
  is("a playlist's address", net_again_named_list("https://a.example/live/12.m3u8?token=1"), 1);
  is("a stream's address", net_again_named_list("http://a.example:8080/u/p/12.ts"), 0);
  is("an address that says nothing", net_again_named_list("http://a.example/play/12"), 0);
  is("no address", net_again_named_list(NULL), 0);

  is("hls", net_again_list("hls"), 1);
  is("dash", net_again_list("dash"), 1);
  is("a transport stream", net_again_list("mpegts"), 0);
  is("mkv", net_again_list("mkv"), 0);
  is("no format", net_again_list(NULL), 0);

  /* lines as FFmpeg writes them */
  is("a playlist over https", net_again_short("https: Will reconnect at 1413 in 0 second(s), error=End of file.\n"), 1);
  is("a playlist over http, closed",
     net_again_short("http: Will reconnect at 180 in 0 second(s), error=Input/output error.\n"), 1);
  is("nothing was read yet", net_again_short("http: Will reconnect at 0 in 1 second(s), error=End of file.\n"), 0);
  is("a stream that was cut", net_again_short("http: Will reconnect at 7340032 in 0 second(s), error=End of file.\n"),
     0);
  is("the size where a text ends",
     net_again_short("http: Will reconnect at 262144 in 0 second(s), error=End of file.\n"), 0);
  is("a broken connection",
     net_again_short("http: Will reconnect at 1413 in 0 second(s), error=Connection reset by peer.\n"), 0);
  is("a slow one", net_again_short("https: Will reconnect at 1413 in 0 second(s), error=Operation timed out.\n"), 0);
  is("another line", net_again_short("http: Stream ends prematurely at 180, should be 18446744073709551615\n"), 0);
  is("a line cut short", net_again_short("http: Will reconnect at "), 0);
  is("no line", net_again_short(NULL), 0);
  printf(bad ? "netagain: %d FAILED\n" : "netagain: all passed\n", bad);
  return bad != 0;
}

/* a launcher's link (core/launchlink.h): the title it names, "from the start", and the launches that name none */
#include "core/launchlink.h"
#include <stdio.h>
#include <string.h>

static int failed;
static void link(const char *what, const char *json, size_t n, const char *want, int wantStart) {
  char out[512];
  int start = -1;
  int got = launch_link(json, out, n, &start);
  int ok = want ? got && !strcmp(out, want) && start == wantStart : !got && !out[0] && !start;
  printf("%s %s: \"%s\"%s\n", ok ? "ok  " : "FAIL", what, out, start ? " from the start" : "");
  if (!ok)
    failed++;
}

int main(void) {
  const size_t N = 512;
  link(
      "webOS 6 launch",
      "{\"event\":\"launch\",\"appId\":\"x\",\"parameters\":{\"contentTarget\":\"stremio:///detail/movie/tt15239678\"}}",
      N, "origin:///detail/movie/tt15239678", 0);
  link(
      "relaunch while running",
      "{\"event\":\"relaunch\",\"reason\":\"undefined\",\"parameters\":{\"contentTarget\":\"stremio:///detail/series/tt0388629/tt0388629:1:5\"},\"returnValue\":true}",
      N, "origin:///detail/series/tt0388629/tt0388629:1:5", 0);
  link("older webOS: the parameters themselves", "{\"contentTarget\":\"stremio:///detail/movie/tt0111161\"}", N,
       "origin:///detail/movie/tt0111161", 0);
  link("Home+ with \"cast\" beside it",
       "{\"parameters\":{\"contentTarget\":\"stremio:///detail/movie/tt1\",\"cast\":1}}", N,
       "origin:///detail/movie/tt1", 0);
  link("from the start", "{\"parameters\":{\"contentTarget\":\"stremio:///detail/movie/tt1\",\"fromStart\":true}}", N,
       "origin:///detail/movie/tt1", 1);
  link("fromStart false", "{\"parameters\":{\"contentTarget\":\"stremio:///detail/movie/tt1\",\"fromStart\":false}}", N,
       "origin:///detail/movie/tt1", 0);
  link("fromStart 1 is not true",
       "{\"parameters\":{\"contentTarget\":\"stremio:///detail/movie/tt1\",\"fromStart\":1}}", N,
       "origin:///detail/movie/tt1", 0);
  link("fromStart \"true\" is not true",
       "{\"parameters\":{\"contentTarget\":\"stremio:///detail/movie/tt1\",\"fromStart\":\"true\"}}", N,
       "origin:///detail/movie/tt1", 0);
  link("a launch without parameters", "{\"event\":\"launch\",\"appId\":\"x\",\"parameters\":{}}", N, NULL, 0);
  link("a relaunch without parameters", "{\"event\":\"relaunch\",\"appId\":\"x\"}", N, NULL, 0);
  link("another kind of link", "{\"parameters\":{\"contentTarget\":\"https://example.com/x\"}}", N, NULL, 0);
  link("stremio:///detail/ with nothing after it", "{\"parameters\":{\"contentTarget\":\"stremio:///detail/\"}}", N,
       NULL, 0);
  link("contentTarget not a string", "{\"parameters\":{\"contentTarget\":5}}", N, NULL, 0);
  link("fromStart without a title", "{\"parameters\":{\"fromStart\":true}}", N, NULL, 0);
  link("not JSON", "contentTarget=stremio:///detail/movie/tt1", N, NULL, 0);
  link("no argument", NULL, N, NULL, 0);
  link("too long for the buffer", "{\"parameters\":{\"contentTarget\":\"stremio:///detail/movie/tt0111161\"}}", 32,
       NULL, 0);
  link("just fits", "{\"parameters\":{\"contentTarget\":\"stremio:///detail/movie/tt1\"}}", 27,
       "origin:///detail/movie/tt1", 0);
  link("one short", "{\"parameters\":{\"contentTarget\":\"stremio:///detail/movie/tt1\"}}", 26, NULL, 0);
  if (failed)
    printf("%d failed\n", failed);
  return failed != 0;
}

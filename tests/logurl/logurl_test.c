#include "core/logurl.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void check(const char *in, const char *want) {
  char b[160];
  for (size_t n = 1; n <= sizeof b; n++) {
    size_t len = strlen(want) < n ? strlen(want) : n - 1;
    assert(log_url(in, b, n) == b);
    assert(strlen(b) == len && !strncmp(b, want, len));
  }
}

int main(void) {
  check("http://user:pass@host.example:8080/live/1.ts", "http://host.example:8080");
  check("HTTPS://a@b:c@host/x", "https://host");
  check("http://iptv.example.com:8080/live/myuser/mypass/12345.m3u8", "http://iptv.example.com:8080");
  check("https://h.example?token=XYZ@secret", "https://h.example");
  check("https://h.example#frag", "https://h.example");
  check("http://u:p@[2001:db8::1]:8080/u/p/1.ts", "http://[2001:db8::1]:8080");
  check("host.example:8080/user/pass/1.ts", "(hidden)");
  check("http://ho st\t/x", "(hidden)");
  check("http://", "(hidden)");
  check("", "(none)");
  check(NULL, "(none)");
  char u[10000];
  memset(u, 'x', sizeof u);
  memcpy(u, "http://", 7);
  u[sizeof u - 1] = 0;
  check(u, "(hidden)");
  strcpy(u + sizeof u - 6, "@host");
  check(u, "http://host");
  assert(!strcmp(log_url(u, NULL, 0), ""));
  assert(!strcmp(log_player_message("failed HTTP://host/private"), "(address hidden)"));
  assert(!strcmp(log_player_message("https:\\/\\/host/private"), "(address hidden)"));
  assert(!strcmp(log_player_message("HTTP 403"), "HTTP 403"));
  assert(!strcmp(log_player_message("open https://host/private\n"), "(address hidden)\n"));
  puts("logurl passed");
}

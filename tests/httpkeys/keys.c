/* Exercise the phone pages and the real HTTP handler with local sockets and a fake key. */
#include "../../src/core/httpd.c"
#include <assert.h>

uint32_t ACC, ACC2;

int plat_random(void *p, int n) { return 0; }
const char *i18n_lang(void) { return "en"; }
int i18n_rtl(void) { return 0; }
const char *T(const char *s) { return s; }
int col_parse_text(const char *s, ColSet *out) { return 0; }
void col_free(ColSet *s) {}
char *applog_text(int tail) { return NULL; }
char *logscrub_share(const char *s) { return NULL; }

static int saves;
static int save(const char *s) {
  assert(!strcmp(s, "test+key"));
  saves++;
  return 1;
}
static void check(const char *request, int code) {
  int pair[2], status = 0;
  assert(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
  sendall(pair[0], request, strlen(request));
  shutdown(pair[0], SHUT_WR);
  handle(pair[1]);
  char response[256] = { 0 };
  assert(read(pair[0], response, sizeof response - 1) > 0);
  assert(sscanf(response, "HTTP/1.1 %d", &status) == 1 && status == code);
  close(pair[0]);
  close(pair[1]);
}
int main(void) {
  strcpy(tok, "0123456789abcdef");
  keyFn = traktFn = save;
  for (int i = 0; i < 2; i++) {
    Buf page = { 0 };
    (i ? trakt_page : tmdb_page)(&page);
    assert(strstr(page.p, "x.open(\"POST\"") && !strstr(page.p, "?key="));
    free(page.p);
  }
  check("POST /t/0123456789abcdef/tmdb/set HTTP/1.1\r\nContent-Length: 8\r\n\r\ntest+key", 204);
  check("POST /t/0123456789abcdef/trakt/set HTTP/1.1\r\nContent-Length: 8\r\n\r\ntest+key", 204);
  check("GET /t/0123456789abcdef/tmdb/set?key=test HTTP/1.1\r\n\r\n", 404);
  check("POST /t/0123456789abcdef/tmdb/set HTTP/1.1\r\nContent-Length: 8\r\n\r\ntest", 400);
  assert(saves == 2);
  puts("httpkeys passed");
  return 0;
}

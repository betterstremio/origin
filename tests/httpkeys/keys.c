/* Exercise the phone pages and the real HTTP handler with local sockets and a fake key, and the address and port a code
   is made of when the system lists no interfaces or another program has the usual port. */
#define SB_PREVIEW 1 /* (the server on this machine only) */
#include <ifaddrs.h>
static int listMode;
static int fake_getifaddrs(struct ifaddrs **out);
static void fake_freeifaddrs(struct ifaddrs *i);
#define getifaddrs fake_getifaddrs
#define freeifaddrs fake_freeifaddrs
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
/* 0 refused, 1 an empty list, 2 loopback, a self-assigned address, then a real one */
static int fake_getifaddrs(struct ifaddrs **out) {
  static struct ifaddrs e[3];
  static struct sockaddr_in a[3];
  static const char *const ip[3] = { "127.0.0.1", "169.254.7.7", "192.168.1.23" };
  *out = NULL;
  if (!listMode) {
    errno = EACCES;
    return -1;
  }
  for (int i = 0; listMode == 2 && i < 3; i++) {
    a[i].sin_family = AF_INET;
    inet_pton(AF_INET, ip[i], &a[i].sin_addr);
    e[i].ifa_addr = (struct sockaddr *)&a[i];
    e[i].ifa_flags = IFF_UP | (i ? 0 : IFF_LOOPBACK);
    e[i].ifa_next = i < 2 ? &e[i + 1] : NULL;
    *out = e;
  }
  return 0;
}
static void fake_freeifaddrs(struct ifaddrs *i) {
  (void)i;
}
static void addresses(void) {
  char route[64], ip[64], url[200], want[100];
  int routed = route_ip(route, sizeof route); /* (0 on a machine with no network: then there is no address either) */
  for (listMode = 0; listMode < 2; listMode++) {
    assert(lan_ip(ip, sizeof ip) == routed);
    assert(!routed || (!strcmp(ip, route) && strncmp(ip, "127.", 4) && strncmp(ip, "169.254.", 8)));
  }
  assert(lan_ip(ip, sizeof ip) && !strcmp(ip, "192.168.1.23")); /* the list goes first when it has one */
  int taken = listen_at(HTTPD_PORT); /* (-1: something on this machine has it already) */
  assert(httpd_url("/collections", url, sizeof url) && port > HTTPD_PORT && port < HTTPD_PORT + HTTPD_PORTS);
  snprintf(want, sizeof want, "http://192.168.1.23:%d/t/0123456789abcdef/collections", port);
  assert(!strcmp(url, want));
  struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons((unsigned short)port) };
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  int c = socket(AF_INET, SOCK_STREAM, 0);
  assert(!connect(c, (struct sockaddr *)&a, sizeof a)); /* the address given is the one that answers */
  close(c);
  if (taken >= 0)
    close(taken);
}
/* a collections file is answered once the main thread has saved it, or could not */
static int colSaves, away, colTold;
int app_away(void) {
  return away;
}
static void *col_main(void *ud) {
  (void)ud;
  char *t = NULL;
  for (int i = 0; i < 500 && !(t = httpd_take_collections()); i++)
    usleep(5000);
  assert(t);
  free(t);
  usleep(30000);
  colTold = httpd_collections_done(colSaves);
  return NULL;
}
static void collections_saved(void) {
  static const int want[] = { 507, 204 };
  for (colSaves = 0; colSaves < 2; colSaves++) {
    pthread_t th;
    assert(!pthread_create(&th, NULL, col_main, NULL));
    assert(col_hand(strdup("[]")) == want[colSaves]);
    pthread_join(th, NULL);
    assert(colTold);
  }
  /* the app is in the back: kept for its return, and it is the app that tells how it went */
  colSaves = 0;
  away = 1;
  assert(col_hand(strdup("[1]")) == 202);
  away = 0;
  col_main(NULL);
  assert(!colTold);
  pthread_t th;
  assert(!pthread_create(&th, NULL, col_main, NULL) && col_hand(strdup("[]")) == 507);
  pthread_join(th, NULL);
  assert(colTold);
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
  /* what is typed is taken only while the search page looks for it, else the phone hears that it was not */
  char typedText[80] = "";
  typed.askedAt = mono() - 60;
  check("GET /t/0123456789abcdef/q?text=dune HTTP/1.1\r\n\r\n", 409);
  int seq = httpd_typed(0, typedText, sizeof typedText);
  assert(seq == 0 && !typedText[0]);
  check("GET /t/0123456789abcdef/q?text=dune HTTP/1.1\r\n\r\n", 204);
  assert(httpd_typed(seq, typedText, sizeof typedText) == 1 && !strcmp(typedText, "dune"));
  /* a page from an earlier start of the app, and every page has a word for it */
  check("GET /t/fedcba9876543210/q?text=dune HTTP/1.1\r\n\r\n", 404);
  void (*pages[])(Buf *) = { search_page, tmdb_page, trakt_page, iptv_page, col_page };
  for (int i = 0; i < 5; i++) {
    Buf page = { 0 };
    pages[i](&page);
    assert(strstr(page.p, "x.status===404?\"Scan the code on the TV again\":"));
    free(page.p);
  }
  /* no page has an id twice (a script would take the wrong field: the Xtream password was the background), and every
     text of a page is in the list that is translated */
  for (int i = 0; i < 5; i++) {
    Buf page = { 0 };
    pages[i](&page);
    for (char *p = page.p; (p = strstr(p, " id=\"")); p += 5) {
      char id[40];
      snprintf(id, sizeof id, "%.*s\"", (int)strcspn(p + 5, "\""), p + 5);
      char tag[48];
      snprintf(tag, sizeof tag, " id=\"%s", id);
      if (strstr(p + 5, tag)) {
        fprintf(stderr, "page %d has the id %s twice\n", i, id);
        abort();
      }
    }
    free(page.p);
  }
  FILE *f = fopen("src/core/httpd.c", "r");
  assert(f);
  static char src[400000];
  src[fread(src, 1, sizeof src - 1, f)] = 0;
  fclose(f);
  for (char *p = src; (p = strstr(p, "pt(\"")); p += 4) {
    char line[700];
    snprintf(line, sizeof line, "\n  \"%.*s\"", (int)strcspn(p + 4, "\""), p + 4);
    if (!strstr(src, line)) {
      fprintf(stderr, "not translated:%s", line);
      abort();
    }
  }
  /* a page in use keeps the server on; the log's plain address does not */
  deadline = 0;
  check("GET /t/0123456789abcdef/tmdb HTTP/1.1\r\n\r\n", 200);
  assert(deadline > mono() + IDLE_SEC - 60);
  deadline = 0;
  check("GET /t/fedcba9876543210/tmdb HTTP/1.1\r\n\r\n", 404);
  assert(!deadline);
  addresses();
  collections_saved();
  puts("httpkeys passed");
  return 0;
}

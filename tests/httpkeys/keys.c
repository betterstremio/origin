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

static int files;
static char fileName[64], fileOwn[64];
static size_t fileLen;
static int take_file(const char *name, const char *file, const char *text, size_t len) {
  files++;
  snprintf(fileName, sizeof fileName, "%s", name);
  snprintf(fileOwn, sizeof fileOwn, "%s", file);
  fileLen = len;
  assert(!text[len]);
  return !strncmp(text, "#EXTM3U", 7) ? IPTV_FILE_TAKEN
         : !strcmp(text, "hls")       ? IPTV_FILE_HLS
         : !strcmp(text, "full")      ? IPTV_FILE_NO_ROOM
         : !strcmp(text, "disk")      ? IPTV_FILE_NOT_SAVED
                                      : IPTV_FILE_NOT_A_LIST;
}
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
/* a playlist file's page and what it posts */
static void *post_big(void *arg) { /* 40 MB of text, as a phone sends it */
  int fd = (int)(size_t)arg;
  static char mb[1 << 20];
  char h[200];
  memset(mb, 'a', sizeof mb);
  int n = snprintf(h, sizeof h,
                   "POST /t/0123456789abcdef/iptv/file HTTP/1.1\r\nContent-Length: %d\r\n\r\nn\nbig.m3u\n#EXTM3U",
                   (int)(40 * sizeof mb + 17));
  sendall(fd, h, (size_t)n);
  for (int i = 0; i < 40; i++)
    sendall(fd, mb, sizeof mb);
  return NULL;
}
static void playlist_files(void) {
  Buf page = { 0 };
  iptv_page(&page);
  assert(strstr(page.p, "id=\"f\" type=\"file\"") && strstr(page.p, "/file\")") &&
         strstr(page.p, "f.slice(0,16777217)"));
  free(page.p);
#define P "POST /t/0123456789abcdef/iptv/file HTTP/1.1\r\nContent-Length: "
  check(P "18\r\n\r\nMy\na b.m3u\n#EXTM3U", 500); /* (nobody takes files yet) */
  httpd_set_iptv_file_handler(take_file);
  check(P "18\r\n\r\nMy\na b.m3u\n#EXTM3U", 204);
  assert(files == 1 && !strcmp(fileName, "My") && !strcmp(fileOwn, "a b.m3u") && fileLen == 7);
  check(P "10\r\n\r\n\na.m3u\nhls", 415);
  check(P "11\r\n\r\n\na.m3u\nfull", 507);
  check(P "11\r\n\r\n\na.m3u\ndisk", 500);
  check(P "11\r\n\r\n\na.m3u\nhtml", 400);
  assert(files == 5);
  check(P "50\r\n\r\n\na.m3u\n#EXTM3U", 400); /* the phone went away half way */
  check(P "7\r\n\r\n#EXTM3U", 400); /* no names before it */
  check(P "0\r\n\r\n", 400);
  check(P "999999999\r\n\r\n\na.m3u\n#EXTM3U", 413);
  check("GET /t/0123456789abcdef/iptv/file HTTP/1.1\r\n\r\n", 404);
  check("POST /t/0123456789abcdee/iptv/file HTTP/1.1\r\nContent-Length: 15\r\n\r\n\na.m3u\n#EXTM3U",
        404); /* another code */
  fileBusy = 1;
  check(P "14\r\n\r\n\na.m3u\n#EXTM3U", 503); /* one at a time */
  assert(files == 5);
  fileBusy = 0;
  int pair[2];
  char answer[64] = { 0 };
  pthread_t t;
  assert(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0 &&
         !pthread_create(&t, NULL, post_big, (void *)(size_t)pair[0]));
  handle(pair[1]);
  pthread_join(t, NULL);
  assert(read(pair[0], answer, sizeof answer - 1) > 0 && !strncmp(answer, "HTTP/1.1 204", 12));
  assert(files == 6 && !fileBusy && !strcmp(fileOwn, "big.m3u"));
  assert(fileLen > IPTV_MAX_BYTES && fileLen <= FILE_KEEP); /* its start, and more than is kept: known to be cut */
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
  playlist_files();
  addresses();
  puts("httpkeys passed");
  return 0;
}

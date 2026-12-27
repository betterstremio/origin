/* What a phone is told and what it starts here: the receiver (core/cast.c) over real sockets, with its clock moved by
   the test, and the app's side of it (core/castlink.c) with the app around it a stub. */
#include "core/app.h"
#include "core/cast.h"
#include "core/castlink.h"
#include "core/i18n.h"
#include "core/store.h"
#include "core/stremio.h"
#include "core/update.h"
#include "platform/plat.h"
#include "screens/board.h"
#include "screens/login.h"
#include "screens/player.h"
#include "screens/profiles.h"
#include "screens/settings.h"
#include "ui/glass.h"
#include "ui/text.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static double ahead; /* seconds the receiver's clock is in front of the real one (run.sh gives cast.c this one) */
int test_clock(clockid_t c, struct timespec *t) {
  int r = clock_gettime(c, t);
  t->tv_sec += (time_t)ahead;
  return r;
}

/* ---- the app ---- */
Scr SCR = SCR_HOME;
static int away, asking, loading, kids, open_, plays;
static char played[96];
static double playedAt, sought;
static char *tracks_;
int app_away(void) {
  return away;
}
int profiles_asking(void) {
  return asking;
}
int login_loading(void) {
  return loading;
}
int kids_active(void) {
  return kids;
}
int player_open(void) {
  return open_;
}
void player_next_subs(const char *const *urls, const char *const *langs, int n) {
  (void)urls, (void)langs, (void)n;
}
void player_next_art(const char *name, const char *poster, const char *bg, const char *logo) {
  (void)name, (void)poster, (void)bg, (void)logo;
}
void player_play_at(const Stream *s, const char *type, const char *id, const char *vid, double pos) {
  (void)s, (void)type, (void)vid;
  snprintf(played, sizeof played, "%s", id);
  playedAt = pos;
  sought = -1;
  open_ = 1;
  plays++;
}
void player_cast(int cmd, double pos) {
  if (cmd == 3)
    sought = pos;
  if (cmd == 4)
    open_ = 0;
}
int player_cast_state(double *pos, double *dur, char *title, int cap) {
  *pos = *dur = 0;
  snprintf(title, (size_t)cap, "%s", open_ ? played : "");
  return open_ ? CAST_PLAYING : CAST_IDLE;
}
char *player_cast_tracks(void) {
  return tracks_ && open_ ? strdup(tracks_) : NULL;
}
void player_cast_track(const char *kind, const char *id, int ms) {
  (void)kind, (void)id, (void)ms;
}
const char *T(const char *s) {
  return s;
}
const char *store_get(const char *k, const char *def) {
  return !strcmp(k, "castTokens") ? "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
         : !strcmp(k, "castId")   ? "00000000-0000-4000-8000-000000000000"
                                  : def;
}
void store_set(const char *k, const char *v) {
  (void)k, (void)v;
}
static const char *tvName = "TV";
const char *plat_device_name(void) {
  return tvName;
}
const char *update_current(void) {
  return "0";
}
void app_go(Scr s, const void *params, int noStack) {
  (void)s, (void)params, (void)noStack;
}
void app_key(int k, int down, int repeat) {
  (void)k, (void)down, (void)repeat;
}
void toast(const char *msg, int ms, const char *key) {
  (void)msg, (void)ms, (void)key;
}
int acct_is_nuvio(void) {
  return 0;
}
int sb_signed_in(void) {
  return 1;
}
const char *sb_user_id(void) {
  return "";
}
const char *sb_auth_key(void) {
  return "";
}
int sb_forget_local(void) {
  return 1;
}
void board_invalidate(void) {}
void login_finish(const char *ak) {
  (void)ak;
}
int settings_apply_pref(const char *k, const char *v) {
  (void)k, (void)v;
  return 0;
}
unsigned anim_moves;

/* ---- the phone ---- */
typedef struct {
  int fd, n;
  char *buf; /* what came and is not read yet */
} Phone;
static void ticks(int n) {
  for (int i = 0; i < n; i++) {
    castlink_tick(0);
    usleep(1000);
  }
}
static void feed(Phone *p, const char *b, size_t n) {
  while (n > 0) {
    ssize_t k = send(p->fd, b, n, 0);
    if (k > 0) {
      b += k;
      n -= (size_t)k;
    } else if (k < 0 && errno != EAGAIN && errno != EWOULDBLOCK)
      return;
    castlink_tick(0);
  }
}
static void frame(Phone *p, int op, const char *s, size_t n) {
  unsigned char h[14] = { (unsigned char)(0x80 | op) };
  int hl = 2;
  if (n < 126)
    h[1] = (unsigned char)(0x80 | n);
  else if (n < 65536) {
    h[1] = 0x80 | 126;
    h[2] = (unsigned char)(n >> 8);
    h[3] = (unsigned char)n;
    hl = 4;
  } else {
    h[1] = 0x80 | 127;
    for (int i = 0; i < 8; i++)
      h[2 + i] = (unsigned char)((unsigned long long)n >> (56 - 8 * i));
    hl = 10;
  }
  feed(p, (char *)h, (size_t)hl + 4); /* (a mask of zeros: the text as it is) */
  feed(p, s, n);
  ticks(5);
}
static void say(Phone *p, const char *s) {
  frame(p, 1, s, strlen(s));
}
static void pull(Phone *p) {
  for (int idle = 0; idle < 20;) {
    char b[65536];
    ssize_t k = recv(p->fd, b, sizeof b, 0);
    if (k > 0) {
      p->buf = realloc(p->buf, (size_t)(p->n + k + 1));
      memcpy(p->buf + p->n, b, (size_t)k);
      p->n += (int)k;
      p->buf[p->n] = 0;
      idle = 0;
    } else
      idle++;
    ticks(1);
  }
}
/* the last message named t among those that came, and all of them read; "" when there was none */
static char *last(Phone *p, const char *t) {
  static char *out;
  char head[32];
  snprintf(head, sizeof head, "\"t\":\"%s\"", t);
  free(out);
  out = strdup("");
  pull(p);
  int at = 0;
  while (at + 2 <= p->n) {
    unsigned char *b = (unsigned char *)p->buf + at;
    size_t n = b[1] & 127;
    int hl = 2;
    if (n == 126) {
      n = (size_t)b[2] << 8 | b[3];
      hl = 4;
    } else if (n == 127) {
      n = 0;
      for (int i = 2; i < 10; i++)
        n = n << 8 | b[i];
      hl = 10;
    }
    if (at + hl + (long)n > p->n)
      break;
    char *m = strndup((char *)b + hl, n);
    if (strstr(m, head)) {
      free(out);
      out = m;
    } else
      free(m);
    at += hl + (int)n;
  }
  p->n = 0;
  return out;
}
static Phone phone(int paired) {
  Phone p = { .fd = socket(AF_INET, SOCK_STREAM, 0) };
  struct sockaddr_in a;
  memset(&a, 0, sizeof a);
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  a.sin_port = htons(CAST_WS_PORT);
  if (connect(p.fd, (struct sockaddr *)&a, sizeof a)) {
    puts("FAIL no connection");
    exit(1);
  }
  int on = 1; /* (a message is written in two parts: Linux would keep the second for 40 ms) */
  setsockopt(p.fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
  fcntl(p.fd, F_SETFL, O_NONBLOCK);
  const char *up = "GET / HTTP/1.1\r\nUpgrade: websocket\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: "
                   "AAAAAAAAAAAAAAAAAAAAAA==\r\n\r\n";
  feed(&p, up, strlen(up));
  pull(&p);
  p.n = 0;
  if (paired)
    say(&p, "{\"t\":\"hello\",\"token\":\"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\"}");
  return p;
}
static void leave(Phone *p) {
  close(p->fd);
  free(p->buf);
  p->buf = NULL;
  ticks(5);
}
static int gone(Phone *p) { /* the receiver closed it */
  char b[256];
  for (int i = 0; i < 50; i++) {
    ssize_t k = recv(p->fd, b, sizeof b, 0);
    if (!k || (k < 0 && errno != EAGAIN && errno != EWOULDBLOCK))
      return 1;
    ticks(1);
  }
  return 0;
}
static void play(Phone *p, const char *id) {
  char m[200];
  snprintf(m, sizeof m, "{\"t\":\"play\",\"url\":\"http://a/%s\",\"title\":\"%s\",\"meta\":{\"id\":\"%s\"}}", id, id,
           id);
  say(p, m);
}

/* time goes by, and the phone is still there (it answers the receiver's pings) */
static void pass(Phone *p, int seconds) {
  for (; seconds > 0; seconds -= 10) {
    ahead += seconds < 10 ? seconds : 10;
    frame(p, 10, "", 0);
  }
}

static int failed;
static void ok(const char *what, int good) {
  printf("%s %s\n", good ? "ok  " : "FAIL", what);
  failed += !good;
}
static void fresh(void) {
  away = asking = loading = open_ = plays = 0;
  sought = -1;
  played[0] = 0;
}

static void waits(void) {
  Phone a = phone(1), b = phone(1);
  ok("two phones are ready", strstr(last(&a, "ready"), "TV") && strstr(last(&b, "ready"), "TV"));
  fresh();
  play(&a, "one");
  ok("nothing against it: it plays at once", plays == 1 && !strcmp(played, "one") && !*last(&a, "error"));

  fresh();
  ticks(5);
  last(&a, "state");
  asking = 1;
  play(&a, "one");
  ok("who is watching is asked: it does not play", !plays);
  ok("the phone is told to choose", strstr(last(&a, "error"), "Choose a profile on the TV") != NULL);
  ahead += 2;
  char *s = last(&a, "state");
  ok("and that its video is on the way", strstr(s, "\"loading\"") && strstr(s, "\"one\""));
  play(&a, "two");
  say(&a, "{\"t\":\"seek\",\"pos\":700}");
  ok("a jump waits with it", sought < 0);
  asking = 0;
  loading = 1;
  ticks(5);
  ok("the profile is still loading: not yet", !plays);
  loading = 0;
  ticks(5);
  ok("chosen: the last one plays, once, at the jump", plays == 1 && !strcmp(played, "two") && sought == 700);

  fresh();
  asking = 1;
  play(&a, "one");
  leave(&b);
  asking = 0;
  ticks(5);
  ok("another phone leaving changes nothing", plays == 1);
  b = phone(1);

  fresh();
  asking = 1;
  play(&a, "one");
  say(&a, "{\"t\":\"stop\"}");
  asking = 0;
  ticks(5);
  ok("stopped while it waits: let go", !plays && strstr(last(&a, "state"), "\"idle\""));

  asking = 1;
  play(&a, "one");
  say(&a, "{\"t\":\"key\",\"k\":\"home\"}");
  asking = 0;
  ticks(5);
  ok("the phone's Home lets it go too", !plays);

  asking = 1;
  play(&a, "one");
  leave(&a);
  asking = 0;
  ticks(5);
  ok("its phone left: let go", !plays);
  a = phone(1);

  asking = 1;
  play(&a, "one");
  pass(&a, 59);
  ticks(2);
  asking = 0;
  ticks(2);
  ok("answered within the minute: it plays", plays == 1);
  fresh();
  asking = 1;
  play(&a, "one");
  pass(&a, 61);
  ticks(2);
  asking = 0;
  ticks(2);
  ok("not answered in a minute: let go, and told", !plays && strstr(last(&a, "state"), "\"idle\""));

  away = 1;
  play(&a, "one");
  ok("in the back: the phone is told to open the app", strstr(last(&a, "error"), "Open Origin on the TV") != NULL);
  pass(&a, 50);
  away = 0;
  asking = 1;
  ticks(5);
  ok("in front, and now asked who is watching", strstr(last(&a, "error"), "Choose a profile on the TV") != NULL);
  pass(&a, 50);
  asking = 0;
  ticks(5);
  ok("which has a minute of its own", plays == 1 && !strcmp(played, "one"));

  fresh();
  asking = 1;
  play(&a, "one");
  kids = 1;
  ticks(5);
  kids = asking = 0;
  ticks(5);
  ok("Kids mode started meanwhile: let go", !plays);
  leave(&a);
  leave(&b);
  ticks(5);
}

static char *list(int n) {
  char *s = malloc((size_t)n * 120 + 200), *e = s + sprintf(s, "{\"t\":\"tracks\",\"subs\":[");
  for (int i = 0; i < n; i++)
    e += sprintf(e, "%s{\"id\":\"ext2:%d\",\"label\":\"English\",\"from\":\"An addon with a rather long name\"}",
                 i ? "," : "", i);
  sprintf(e, "],\"audio\":[],\"end\":1}");
  return s;
}
static void long_messages(void) {
  static const int N[] = { 1, 300, 700, 1000, 5000 };
  Phone a = phone(1);
  fresh();
  play(&a, "one");
  for (int i = 0; i < 5; i++) {
    free(tracks_);
    tracks_ = list(N[i]);
    ahead += 1;
    char what[80];
    snprintf(what, sizeof what, "%d subtitles reach the phone (%zu bytes)", N[i], strlen(tracks_));
    ok(what, !strcmp(last(&a, "tracks"), tracks_));
    say(&a, "{\"t\":\"tracks?\"}");
    ok("and again when asked for", !strcmp(last(&a, "tracks"), tracks_));
  }
  /* a list that found no room is tried again, not taken as told */
  free(tracks_);
  tracks_ = list(9000);
  for (int i = 0; i < 30; i++) {
    tracks_[strlen(tracks_) - 2] = (char)('1' + i % 9);
    ahead += 1;
    ticks(1);
  }
  int got = !strcmp(last(&a, "tracks"), tracks_);
  ahead += 1;
  ticks(2);
  ok("a phone slow to read has the last list in the end", !strcmp(last(&a, "tracks"), tracks_) || got);
  free(tracks_);
  tracks_ = NULL;

  char *big = malloc(400000), *e = big + sprintf(big, "{\"t\":\"play\",\"url\":\"http://a/x\",\"title\":\"x\",\"meta\":"
                                                      "{\"id\":\"big\"},\"subs\":[");
  for (int i = 0; i < 3000; i++)
    e +=
        sprintf(e, "%s{\"url\":\"http://a/some/long/address/of/a/subtitle/%d.srt\",\"lang\":\"eng\"}", i ? "," : "", i);
  sprintf(e, "]}");
  plays = 0;
  say(&a, big);
  ok("a play with 3000 subtitles plays", plays == 1 && !strcmp(played, "big") && !gone(&a));
  plays = 0;
  size_t n = strlen(big);
  unsigned char h[8] = { 1, 0x80 | 126, 0x40, 0 }; /* the same in pieces of 16 KB */
  for (size_t at = 0; at < n; at += 16384) {
    size_t k = n - at < 16384 ? n - at : 16384;
    h[0] = (unsigned char)((at ? 0 : 1) | (at + k == n ? 0x80 : 0));
    h[2] = (unsigned char)(k >> 8);
    h[3] = (unsigned char)k;
    feed(&a, (char *)h, 8);
    feed(&a, big + at, k);
  }
  ticks(5);
  ok("in pieces too", plays == 1);
  Phone b = phone(0);
  frame(&b, 1, big, strlen(big));
  ok("a phone that has not paired may not send that much", gone(&b));
  unsigned char huge[14] = { 0x81, 0x80 | 127, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
  feed(&a, (char *)huge, sizeof huge);
  ok("nor may any phone send without end", gone(&a));
  free(big);
  leave(&a);
  leave(&b);
}

/* what a phone that looks for TVs hears */
static cJSON *look(void) {
  int fd = socket(AF_INET, SOCK_DGRAM, 0);
  struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(CAST_UDP_PORT) };
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  sendto(fd, "SBORIGIN?", 9, 0, (struct sockaddr *)&a, sizeof a);
  fcntl(fd, F_SETFL, O_NONBLOCK);
  static char b[4096];
  ssize_t n = -1;
  for (int i = 0; i < 100 && n <= 0; i++) {
    ticks(1);
    n = recv(fd, b, sizeof b - 1, 0);
  }
  close(fd);
  b[n > 0 ? n : 0] = 0;
  return cJSON_Parse(b);
}
static void names(void) {
  static char lng[600];
  memset(lng, 'n', sizeof lng - 1);
  const char *const N[] = { "TV", "Ana's \"big\" TV", "back\\slash", lng };
  const char *const W[] = { "a phone that looks for TVs finds this one", "with a quote in its name too",
                            "and a backslash", "and a very long name" };
  for (int i = 0; i < 4; i++) {
    tvName = N[i];
    cJSON *o = look();
    const char *n = cJSON_GetStringValue(cJSON_GetObjectItem(o, "name"));
    ok(W[i], n && !strcmp(n, N[i]) && cJSON_GetNumberValue(cJSON_GetObjectItem(o, "port")) == CAST_WS_PORT &&
                 cJSON_IsTrue(cJSON_GetObjectItem(o, "paired")));
    cJSON_Delete(o);
  }
  tvName = "TV";
}

int main(void) {
  signal(SIGPIPE, SIG_IGN);
  castlink_start();
  waits();
  long_messages();
  names();
  kids = 1;
  castlink_tick(0);
  printf(failed ? "%d FAILED\n" : "all passed\n", failed);
  return failed != 0;
}

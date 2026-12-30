/* The playlists kept for Live TV (core/iptv_lists.c) with the store, the network and the cache stubbed: a playlist kept
   from an earlier run answers with no network, adding by link, login and phone, the rows and their pages, a channel's
   details and stream, ids that stay the same through a fetch, a failed fetch that keeps the copy, removal; in runs of
   their own, the guide kept on the disk ("guide") and the choices an older version saved ("ids"). */
#include "core/iptv_lists.h"
#include "core/iptv.h"
#include "core/iptv_guide.h"
#include "core/net.h"
#include "core/store.h"
#include "core/httpd.h"
#include "core/i18n.h"
#include "core/app.h"
#include "platform/plat.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <zlib.h>
#include <unistd.h>
#include <sys/stat.h>
#include <time.h>

const char *i18n_lang(void) {
  return "en";
}
static int fails;
#define CHECK(c)                                           \
  do {                                                     \
    if (!(c)) {                                            \
      fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); \
      fails++;                                             \
    }                                                      \
  } while (0)

/* ---- stubs ---- */
static char dir[200];
static int storeSets, failWrite;
static char lastFetchUrl[4100];
static NetCb fetchCb;
static void *fetchUd;
static int fetches;
const char *store_data_dir(void) {
  return dir;
}
static int liveTab;
const char *store_get(const char *key, const char *def) {
  return liveTab && !strcmp(key, "liveTab") ? "true" : def;
}
void store_set(const char *key, const char *value) {
  (void)key;
  (void)value;
  storeSets++;
}
static int writes;
int store_write_atomic(const char *path, const void *data, size_t len) {
  writes++;
  if (failWrite)
    return 0;
  FILE *f = fopen(path, "wb");
  if (!f)
    return 0;
  int ok = fwrite(data, 1, len, f) == len;
  return fclose(f) == 0 && ok;
}
typedef struct {
  char key[64];
  unsigned char *data;
  size_t len;
} CEnt;
static CEnt cache[8];
static int writesEmpty;
unsigned char *cache_read(const char *key, long maxAge, size_t *len) {
  (void)maxAge;
  for (int i = 0; i < 8; i++)
    if (!strcmp(cache[i].key, key) && cache[i].len) {
      unsigned char *c = malloc(cache[i].len + 1);
      memcpy(c, cache[i].data, cache[i].len);
      c[cache[i].len] = 0;
      *len = cache[i].len;
      return c;
    }
  return NULL;
}
void cache_write(const char *key, const unsigned char *data, size_t len) {
  int at = -1;
  for (int i = 0; i < 8 && at < 0; i++)
    if (!strcmp(cache[i].key, key))
      at = i;
  for (int i = 0; i < 8 && at < 0; i++)
    if (!cache[i].key[0])
      at = i;
  free(cache[at].data);
  snprintf(cache[at].key, sizeof cache[at].key, "%s", key);
  cache[at].data = malloc(len + 1);
  memcpy(cache[at].data, data, len);
  cache[at].len = len;
  if (!len)
    writesEmpty++;
}
static cJSON *library; /* My List */
cJSON *lib_all(void) {
  return library;
}
static struct {
  NetCb cb;
  void *ud;
} filePend[16];
unsigned net_file(const char *path, NetCb cb, void *ud) {
  (void)path;
  for (int i = 0; i < 16; i++)
    if (!filePend[i].cb) {
      filePend[i].cb = cb;
      filePend[i].ud = ud;
      return 1;
    }
  return 0;
}
static void pump(void) { /* the next frame */
  for (int i = 0; i < 16; i++)
    if (filePend[i].cb) {
      NetCb cb = filePend[i].cb;
      filePend[i].cb = NULL;
      cb(404, NULL, 0, filePend[i].ud);
    }
}
static size_t lastMaxBody;
unsigned net_get_bg_start(const char *url, int timeoutMs, size_t maxBody, NetCb cb, void *ud) {
  (void)timeoutMs;
  /* (one byte over what iptv_parse reads, so that it cuts at a line end) */
  CHECK(maxBody == IPTV_MAX_BYTES + 1);
  lastMaxBody = maxBody;
  snprintf(lastFetchUrl, sizeof lastFetchUrl, "%s", url);
  fetchCb = cb;
  fetchUd = ud;
  fetches++;
  return 1;
}
static void answer_fetch(int status, const char *body) {
  NetCb cb = fetchCb;
  fetchCb = NULL;
  CHECK(cb != NULL);
  if (cb)
    cb(status, (const unsigned char *)(body ? body : ""), body ? strlen(body) : 0, fetchUd);
}
/* a guide: asked for on a thread, which waits here for its answer (the oldest first) */
static pthread_mutex_t gmu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t gcv = PTHREAD_COND_INITIALIZER;
static char guideUrl[400];
static int guideAsks, guideAnswers, guideStatus;
static const unsigned char *guideBody;
static size_t guideLen, guidePiece = 7;
int net_text_sync(const char *url, NetSink sink, void *ud, int stallSec) {
  (void)stallSec;
  pthread_mutex_lock(&gmu);
  int me = ++guideAsks;
  snprintf(guideUrl, sizeof guideUrl, "%s", url);
  while (guideAnswers < me)
    pthread_cond_wait(&gcv, &gmu);
  int status = guideStatus;
  for (size_t i = 0; i < guideLen && status != -1; i += guidePiece)
    if (!sink(guideBody + i, guideLen - i < guidePiece ? guideLen - i : guidePiece, ud))
      status = -1;
  guideLen = 0;
  guideStatus = -2;
  pthread_cond_broadcast(&gcv);
  pthread_mutex_unlock(&gmu);
  return status;
}
static int guide_asks(int least) { /* how often a guide was asked for, the one that is on its way too */
  for (int i = 0;; i++) {
    pthread_mutex_lock(&gmu);
    int n = guideAsks;
    pthread_mutex_unlock(&gmu);
    if (n >= least || i == 2000)
      return n;
    nanosleep(&(struct timespec){ 0, 1000000 }, NULL);
  }
}
static void answer_bytes(int status, const void *body, size_t len) {
  CHECK(guide_asks(guideAnswers + 1) > guideAnswers);
  pthread_mutex_lock(&gmu);
  guideStatus = status;
  guideBody = body;
  guideLen = len;
  guideAnswers++;
  pthread_cond_broadcast(&gcv);
  while (guideStatus != -2)
    pthread_cond_wait(&gcv, &gmu);
  pthread_mutex_unlock(&gmu);
}
static void answer_guide(int status, const char *body) {
  answer_bytes(status, body, body ? strlen(body) : 0);
}
static void guide_wait(void) { /* the guide is read on a thread, and taken in by a frame */
  IptvInfo in;
  for (int i = 0; i < 200; i++) {
    struct timespec ms = {0, 1000000};
    nanosleep(&ms, NULL);
    iptv_tick(1);
    if (i > 20 && iptv_info(0, &in) && in.guideState != 1)
      return;
  }
}
static void *httpHandler;
void httpd_set_iptv_handler(int (*fn)(const char *body)) {
  httpHandler = (void *)fn;
}
const char *T(const char *en) {
  return en;
}
const char *T1(const char *en, const char *k, const char *v) {
  (void)k;
  (void)v;
  return en;
}
int plat_random(void *buf, int n) {
  static unsigned char c = 0x10;
  unsigned char *b = buf;
  for (int i = 0; i < n; i++)
    b[i] = (unsigned char)(c++ * 37);
  return 1;
}
static double nowIs = 100;
static float idleIs = 5;
double app_now(void) {
  return nowIs;
}
float app_idle(void) {
  return idleIs;
}

/* ---- helpers ---- */
static char *playlist(int n, int reversed, int token) {
  size_t cap = (size_t)n * 200 + 64;
  char *t = malloc(cap);
  size_t o = (size_t)snprintf(t, cap, "#EXTM3U\n");
  for (int k = 0; k < n; k++) {
    int i = reversed ? n - 1 - k : k;
    o += (size_t)snprintf(t + o, cap - o,
                          "#EXTINF:-1 tvg-id=\"c%d\" tvg-logo=\"http://l/%d.png\" group-title=\"%s\",Chan %d\n"
                          "http://s.example/live/u/p/%d.ts?t=%d\n",
                          i, i,
                          i % 3 == 0   ? "News"
                          : i % 3 == 1 ? "Sport"
                                       : "Film",
                          i, i, token);
  }
  return t;
}
static ItemList *got;
static int gotMore, gotCalls;
static void on_items(ItemList *l, int more, void *ud) {
  (void)ud;
  got = l;
  gotMore = more;
  gotCalls++;
}
static void clear_got(void) {
  itemlist_free(got);
  got = NULL;
  gotCalls = 0;
}
void itemlist_free(ItemList *l) {
  if (!l)
    return;
  free(l->items);
  free(l);
}
static const char *LID = "aaaaaaaa";

/* the module started afresh with what is on the disk: a run of its own (it is read once a run) */
static int system_self(const char *me, const char *arg) {
  char cmd[600];
  snprintf(cmd, sizeof cmd, "\"%s\" %s", me, arg);
  return system(cmd) != 0;
}
static void write_lists(const char *json) {
  char path[300];
  snprintf(path, sizeof path, "%s/iptv-lists.json", dir);
  FILE *f = fopen(path, "wb");
  fputs(json, f);
  fclose(f);
}
static const char *read_lists(void) {
  static char t[8000];
  char path[300];
  snprintf(path, sizeof path, "%s/iptv-lists.json", dir);
  FILE *f = fopen(path, "rb");
  size_t n = f ? fread(t, 1, sizeof t - 1, f) : 0;
  t[n] = 0;
  if (f)
    fclose(f);
  return t;
}
static void guide_text(char *out, size_t cap, time_t now, const char *title) {
  time_t start = now - 60, end = now + 3600;
  char a[40], b[40];
  strftime(a, sizeof a, "%Y%m%d%H%M%S", gmtime(&start));
  strftime(b, sizeof b, "%Y%m%d%H%M%S", gmtime(&end));
  snprintf(out, cap, "<tv><programme start='%s' stop='%s' channel='C1'><title>%s</title></programme></tv>", a, b,
           title);
}
static int on_now(const char *title) {
  IptvShow s[4];
  Item it;
  return iptv_item(LID, 1, 0, &it) && iptv_channel_shows(it.id, time(NULL), s, 4) == 1 && !strcmp(s[0].title, title);
}
static int done(void) {
  char path[300];
  snprintf(path, sizeof path, "%s/iptv-lists.json", dir);
  unlink(path);
  rmdir(dir);
  return fails != 0;
}
/* ---- a guide of any size, taken in piece by piece ---- */
static unsigned char *gz(const void *p, size_t n, size_t *out) {
  z_stream z;
  memset(&z, 0, sizeof z);
  deflateInit2(&z, 1, Z_DEFLATED, 16 + MAX_WBITS, 8, Z_DEFAULT_STRATEGY);
  size_t cap = deflateBound(&z, n) + 64;
  unsigned char *o = malloc(cap);
  z.next_in = (Bytef *)(uintptr_t)p;
  z.avail_in = (uInt)n;
  z.next_out = o;
  z.avail_out = (uInt)cap;
  CHECK(deflate(&z, Z_FINISH) == Z_STREAM_END);
  *out = cap - z.avail_out;
  deflateEnd(&z);
  return o;
}
static unsigned char *sieve(const uint64_t *keys, int n, time_t now, const void *p, size_t len, size_t piece,
                            size_t *out, int *more) {
  IptvSieve *s = iptv_sieve_new(keys, n, now);
  int go = 1;
  for (size_t i = 0; i < len && go; i += piece) {
    size_t k = len - i < piece ? len - i : piece;
    unsigned char *own = malloc(k); /* (a read past a piece is seen by the sanitizer) */
    memcpy(own, (const unsigned char *)p + i, k);
    go = iptv_sieve_add(s, own, k);
    free(own);
  }
  if (more)
    *more = go;
  return iptv_sieve_end(s, out);
}
/* the forms guides are written in: each gives one programme of channel "a", 09:00 to 11:00 UTC, called want */
static void guide_forms(time_t now) {
#define AT "start=\"20300101090000 +0000\" stop=\"20300101110000 +0000\""
  static const struct {
    const char *xml, *want, *desc;
  } T[] = {
    { "<programme channel=\"a\" start=\"20300101100000 BST\" stop=\"20300101120000 CET\"><title>One</title></programme>",
      "One", "" },
    { "<programme channel=\"a\" start=\"20300101100000 +01:00\" stop=\"2030010111\"><title>One</title></programme>",
      "One", "" },
    { "<programme channel=\"a\" start=\"20300101090000 +0000 \" stop=\"203001011100 Z\"><title>One</title></programme>",
      "One", "" },
    { "<programme channel=\" a \" " AT ">\n<title>\n  One\n</title></programme>", "One", "" },
    { "<programme channel=\"a\" note=\"1 > 0\" " AT "><title>One</title></programme>", "One", "" },
    { "<programme channel=\"a\" " AT "/><programme channel=\"a\" " AT "><title>One</title></programme>", "One", "" },
    { "<programme channel=\"a\" " AT "><title>Bad</title><desc>Star<programme channel=\"a\" " AT
      "><title>One</title></programme>",
      "One", "" },
    { "<programme channel=\"a\" " AT "><title>Caf&eacute;&nbsp;&Ntilde;and&uacute; &amp; T&M;</title>"
      "<desc>First.&#13;Then&#10;more</desc></programme>",
      "Caf\xc3\xa9 \xc3\x91\x61nd\xc3\xba & T&M;", "First. Then more" },
    { "<programme channel=\"a\" " AT "><title lang=\"es\">Uno</title><title lang=\"en-GB\">One</title>"
      "<desc lang=\"es\">Dicho</desc><desc lang=\"en\">Said</desc></programme>",
      "One", "Said" },
    { "<programme channel=\"a\" " AT "><title lang=\"es\">Uno</title><title lang=\"en\"/>"
      "<title lang=\"fr\">Un</title><desc lang=\"es\">Dicho</desc></programme>",
      "Uno", "Dicho" },
  };
  uint64_t key = iptv_guide_key("a");
  for (size_t i = 0; i < sizeof T / sizeof *T; i++) {
    IptvSieve *v = iptv_sieve_new(&key, 1, now);
    iptv_sieve_lang(v, "en");
    iptv_sieve_add(v, (const unsigned char *)T[i].xml, strlen(T[i].xml));
    size_t n = 0;
    unsigned char *t = iptv_sieve_end(v, &n);
    IptvGuide *g = t ? iptv_guide_read(t, n, now) : NULL;
    IptvShow s[2];
    char said[40] = "";
    int k = iptv_guide_shows(g, "a", now, s, 2);
    if (k == 1)
      iptv_guide_desc(g, "a", s[0].start, said, sizeof said);
    if (k != 1 || strcmp(s[0].title, T[i].want) || strcmp(said, T[i].desc) || s[0].stop - s[0].start != 7200) {
      fprintf(stderr, "FAIL guide form %d: %d, \"%s\", \"%s\"\n", (int)i, k, k ? s[0].title : "", said);
      fails++;
    }
    iptv_guide_free(g);
    free(t);
  }
#undef AT
}
static void sieve_tests(time_t now) { /* now: 2030-01-01 09:30 UTC */
#define P(ch, from, to, rest) "<programme start='" from "' stop='" to "' channel='" ch "'>" rest "</programme>"
  static const char X[] = "<?xml version='1.0'?><tv><channel id='a'><display-name>A</display-name></channel>\n" P(
      "a&amp;b", "20300101090000 +0000", "20300101100000 +0000",
      "<title>One</title><title lang='es'>Uno</title><category>News</category><icon src='x'/><desc>Said</desc>")
      P("other", "20300101090000 +0000", "20300101100000 +0000", "<title>Not ours</title>")
          P("a&amp;b", "20300101080000 +0000", "20300101090000 +0000", "<title>Over</title>")
              P("a&amp;b", "20300102200000 +0000", "20300102210000 +0000", "<title>Tomorrow night</title>")
                  P("a&amp;b", "20300103090000 +0000", "20300103100000 +0000", "<title>Too far</title>")
                      P("a&amp;b", "20300101100000 +0000", "20300101110000 +0000",
                        "<title><![CDATA[Two]]></title>") "</tv>";
#undef P
  uint64_t key = iptv_guide_key("a&B");
  size_t n, g1, g2;
  unsigned char *one = gz(X, sizeof X - 1, &g1), *two = gz(one, g1, &g2);
  const void *form[] = { X, one, two }; /* as it is, a .gz file, a .gz file packed again on the way */
  size_t size[] = { sizeof X - 1, g1, g2 };
  for (int f = 0; f < 3; f++)
    for (size_t piece = 1; piece < 2000; piece = piece * 2 + 1) {
      int more;
      unsigned char *t = sieve(&key, 1, now, form[f], size[f], piece, &n, &more);
      CHECK(t && more && n < 700 && !memmem(t, n, "Not ours", 8) && !memmem(t, n, "Over", 4) &&
            !memmem(t, n, "Too far", 7) && !memmem(t, n, "News", 4) && memmem(t, n, "Tomorrow night", 14));
      IptvGuide *g = iptv_guide_read(t, n, now);
      IptvShow s[4];
      char said[20];
      CHECK(iptv_guide_shows(g, "a&b", now, s, 4) == 2 && !strcmp(s[0].title, "One") && !strcmp(s[1].title, "Two"));
      CHECK(iptv_guide_desc(g, "a&b", s[0].start, said, sizeof said) && !strcmp(said, "Said"));
      iptv_guide_free(g);
      g = iptv_guide_read(t, n, now + 86400); /* a day later the copy still has something */
      CHECK(iptv_guide_shows(g, "a&b", now + 86400, s, 4) == 1);
      iptv_guide_free(g);
      free(t);
    }
  /* damaged half way: what came before is there; nothing of it asked for: nothing */
  one[g1 - 60] ^= 0x55;
  one[g1 - 61] ^= 0x55;
  free(sieve(&key, 1, now, one, g1, 50, &n, NULL));
  CHECK(!sieve(&(uint64_t){ 1 }, 1, now, X, sizeof X - 1, 100, &n, NULL) && !n);
  CHECK(!sieve(&key, 1, now, "", 0, 100, &n, NULL) && !sieve(&key, 1, now, "\x1f", 1, 100, &n, NULL));
  free(one);
  free(two);
  /* 60 MB: 2 000 000 bytes before the first programme, 6000 channels, ours the last ones listed */
  size_t cap = 70u << 20, o = 0;
  char *big = malloc(cap);
  o += (size_t)snprintf(big, cap, "<tv>");
  while (o < 2000000)
    o += (size_t)snprintf(big + o, cap - o, "<channel id='x'><display-name>A channel</display-name></channel>\n");
  for (int c = 0; c < 6000; c++)
    for (int h = 0; h < 24; h++)
      o +=
          (size_t)snprintf(big + o, cap - o,
                           "<programme start='203001%02d%02d0000 +0000' stop='203001%02d%02d5900 +0000' channel='ch%d'>"
                           "<title>Show %d of %d</title><desc>%0300d</desc></programme>\n",
                           1 + (h + 9) / 24, (h + 9) % 24, 1 + (h + 9) / 24, (h + 9) % 24, c, h, c, 0);
  o += (size_t)snprintf(big + o, cap - o, "</tv>");
  CHECK(o > 3 * (size_t)IPTV_MAX_BYTES && o < cap);
  uint64_t few[2] = { iptv_guide_key("ch5998"), iptv_guide_key("CH5999") };
  if (few[0] > few[1]) {
    uint64_t t = few[0];
    few[0] = few[1];
    few[1] = t;
  }
  unsigned char *t = sieve(few, 2, now, big, o, 16384, &n, NULL);
  IptvGuide *g = iptv_guide_read(t, n, now);
  IptvShow s[30];
  CHECK(iptv_guide_shows(g, "ch5998", now, s, 30) == 24 && iptv_guide_shows(g, "ch5999", now, s, 30) == 24 &&
        !strcmp(s[23].title, "Show 23 of 5999") && !iptv_guide_shows(g, "ch1", now, s, 30));
  iptv_guide_free(g);
  free(t);
  /* every channel wanted: never over what is read of one, and the descriptions give way before the programmes do */
  int more;
  t = sieve(NULL, 0, now, big, o, 16384, &n, &more);
  g = iptv_guide_read(t, n, now);
  char said[400];
  CHECK(n <= IPTV_MAX_BYTES && n > IPTV_MAX_BYTES / 2 && iptv_guide_shows(g, "ch0", now, s, 30) == 24 &&
        iptv_guide_desc(g, "ch0", s[0].start, said, sizeof said) && iptv_guide_shows(g, "ch3500", now, s, 30) == 24 &&
        !iptv_guide_desc(g, "ch3500", s[0].start, said, sizeof said));
  iptv_guide_free(g);
  free(t);
  /* a programme that never ends does not take the ones after it, nor the memory */
  memset(big + 100, 'x', 1u << 20);
  memcpy(big + 60, "<programme start=", 17);
  t = sieve(few, 2, now, big, o, 5000, &n, NULL);
  CHECK(t && n > 1000);
  free(t);
  free(big);
}
/* the guide: from the disk at once, from the network as soon as its playlist is in use, a film alone puts it off */
static int guide_run(void) {
  char json[600], text[600], ck[40];
  time_t now = time(NULL);
  char *list = playlist(9, 0, 1);
  cache_write("iptv:aaaaaaaa", (unsigned char *)list, strlen(list));
  free(list);
  guide_text(text, sizeof text, now, "From the disk");
  size_t pn;
  unsigned char *pack = iptv_guide_pack((unsigned char *)text, strlen(text), 4096, &pn);
  cache_write("iptvguide:aaaaaaaa", pack, pn);
  free(pack);
  snprintf(json, sizeof json,
           "[{\"id\":\"aaaaaaaa\",\"name\":\"L\",\"url\":\"http://l.example/l.m3u\",\"at\":%ld,\"n\":9,\"guideAt\":%ld,"
           "\"prefs\":{\"guide\":\"http://g.example/g.xml\"}}]",
           (long)now, (long)now - 7 * 3600);
  write_lists(json);
  nowIs = 3; /* the app has just begun */
  iptv_tick(0);
  iptv_tick(0);
  IptvInfo in;
  CHECK(guideAsks == 0 && iptv_info(0, &in) && in.guideState == 1); /* (nobody asked for the playlist yet) */
  CHECK(iptv_order_count(LID, -1) == 3);
  iptv_tick(IPTV_BUSY);
  CHECK(iptv_info(0, &in) && in.guideState == 1 && guideAsks == 0); /* a film: later */
  iptv_tick(IPTV_BUSY_LIVE);
  guide_wait();
  CHECK(iptv_info(0, &in) && in.guideState == 2 && on_now("From the disk"));
  CHECK(guideAsks == 0); /* (guide_wait's frames have a film on) */
  iptv_tick(IPTV_BUSY_LIVE); /* seven hours old: a new one, though a channel plays and the app has just begun */
  CHECK(guide_asks(1) == 1 && !strcmp(guideUrl, "http://g.example/g.xml"));
  /* it fails: the kept one stays, and the next try is a minute away, not at once */
  answer_guide(500, NULL);
  guide_wait();
  CHECK(iptv_info(0, &in) && in.guideState == 2 && on_now("From the disk"));
  iptv_tick(IPTV_BUSY_LIVE);
  CHECK(guide_asks(0) == 1);
  iptv_refresh_now();
  iptv_tick(IPTV_BUSY_LIVE);
  CHECK(guide_asks(2) == 2);
  guide_text(text, sizeof text, now, "From the network");
  answer_guide(200, text);
  for (int i = 0; i < 200 && !on_now("From the network"); i++) {
    nanosleep(&(struct timespec){ 0, 1000000 }, NULL);
    iptv_tick(IPTV_BUSY);
  }
  CHECK(on_now("From the network"));
  /* it is the copy now, and gone with the guide */
  size_t n = 0;
  snprintf(ck, sizeof ck, "iptvguide:%s", LID);
  unsigned char *c = cache_read(ck, 0, &n);
  IptvGuide *g = c ? iptv_guide_read(c, n, now) : NULL;
  IptvShow s[2];
  CHECK(iptv_guide_shows(g, "c1", now, s, 2) == 1 && !strcmp(s[0].title, "From the network"));
  iptv_guide_free(g);
  free(c);
  const char *at = strstr(read_lists(), "\"guideAt\":");
  CHECK(at && atol(at + 10) >= (long)now);
  CHECK(iptv_guide_set(LID, "") && !cache_read(ck, 0, &n) && !strstr(read_lists(), "guideAt"));
  return done();
}
/* the playlist and its guide are both due (Live TV opened after a night), and the playlist answers first, with other
   channels: the guide on its way was read for the channels there were */
static int race_run(void) {
#define ONE(t) "#EXTM3U\n#EXTINF:-1 tvg-id=\"" t "\"," t "\nhttp://a/" t "\n"
  time_t now = time(NULL);
  char json[600], old[600], text[1200];
  cache_write("iptv:aaaaaaaa", (const unsigned char *)ONE("o1"), strlen(ONE("o1")));
  snprintf(json, sizeof json,
           "[{\"id\":\"aaaaaaaa\",\"name\":\"L\",\"url\":\"http://l.example/l.m3u\",\"at\":%ld,\"n\":1,"
           "\"prefs\":{\"guide\":\"http://g.example/g.xml\"}}]",
           (long)now - 13 * 3600);
  write_lists(json);
  guide_text(text, sizeof text, now, "New one");
  char *at = strstr(text, "'C1'"); /* one programme of each channel */
  memcpy(at, "'n1'", 4);
  snprintf(old, sizeof old, "%.*s", (int)(strstr(text, "</tv>") - text), text);
  memcpy(strstr(old, "'n1'"), "'o1'", 4);
  snprintf(old + strlen(old), sizeof old - strlen(old), "%s", strstr(text, "<programme"));
  Item it;
  iptv_item(LID, 0, 0, &it);
  nowIs = 20;
  iptv_refresh_now();
  for (int i = 0; i < 200 && !(guide_asks(0) && fetchCb); i++)
    iptv_tick(0);
  CHECK(guide_asks(1) == 1 && fetchCb);
  answer_fetch(200, ONE("n1"));
  answer_guide(200, old);
  for (int i = 0; i < 500 && guide_asks(0) < 2; i++) {
    nanosleep(&(struct timespec){ 0, 1000000 }, NULL);
    iptv_tick(0);
  }
  CHECK(guide_asks(0) == 2);
  if (guide_asks(0) < 2)
    return done();
  /* closed now: the next start does not take the copy for a fresh one either */
  const char *kept = strstr(read_lists(), "\"guideAt\":");
  CHECK(kept && atol(kept + 10) <= (long)now - 6 * 3600 + 5);
  answer_guide(200, old);
  IptvShow s[4];
  int n = 0;
  for (int i = 0; i < 500 && !n; i++) {
    nanosleep(&(struct timespec){ 0, 1000000 }, NULL);
    iptv_tick(0);
    n = iptv_item(LID, 0, 0, &it) ? iptv_channel_shows(it.id, now, s, 4) : 0;
  }
  CHECK(n == 1 && !strcmp(s[0].title, "New one"));
  for (int i = 0; i < 50; i++) /* and that is all, for six hours */
    iptv_tick(0);
  CHECK(guide_asks(0) == 2);
  kept = strstr(read_lists(), "\"guideAt\":");
  CHECK(kept && atol(kept + 10) >= (long)now);
  return done();
}
/* choices an older version kept: they stay with their channels through the update, a refresh and the next start */
static int ids_run(void) {
#define CH(t, name) "#EXTINF:-1 tvg-id=\"" t "\"," name "\nhttp://a/" name "\n"
  static const char *const was = "#EXTM3U\n" CH("la1", "HD") CH("la1", "FHD") CH("la1", "4K");
  cache_write("iptv:aaaaaaaa", (const unsigned char *)was, strlen(was));
  char json[600];
  snprintf(json, sizeof json,
           "[{\"id\":\"aaaaaaaa\",\"name\":\"L\",\"url\":\"http://l.example/l.m3u\",\"at\":%ld,\"n\":3,"
           "\"prefs\":{\"2b64a493e7e5\":{\"favorite\":true},\"2c3551c05bc0\":{\"hidden\":true}}}]",
           (long)time(NULL)); /* (HD and FHD, as 3.2.1 named them) */
  write_lists(json);
  library =
      cJSON_Parse("{\"iptv:aaaaaaaa:2d3551c05d73\":{},\"tt0111161\":{},\"iptv:bbbbbbbb:000000000001\":{}}"); /* 4K */
  IptvChoice c;
  Item it;
  CHECK(iptv_order_count(LID, 0) == 3 && iptv_choice(LID, 0, 0, &c) && c.favorite);
  CHECK(iptv_choice(LID, 0, 1, &c) && c.hidden);
  CHECK(iptv_item(LID, 0, 2, &it) && !strcmp(it.id, "iptv:aaaaaaaa:2d3551c05d73"));
  CHECK(strstr(read_lists(), "\"ids\":\"") != NULL);
  iptv_refresh_now();
  iptv_tick(0);
  answer_fetch(200, "#EXTM3U\n" CH("la1", "8K") CH("la1", "4K") CH("la1", "FHD") CH("la1", "HD"));
  CHECK(iptv_order_count(LID, 0) == 4);
  CHECK(iptv_choice(LID, 0, 0, &c) && !c.favorite && !c.hidden && iptv_choice(LID, 0, 1, &c) && !c.favorite &&
        !c.hidden);
  CHECK(iptv_choice(LID, 0, 2, &c) && c.hidden && iptv_choice(LID, 0, 3, &c) && c.favorite);
  CHECK(iptv_channel_favorite("iptv:aaaaaaaa:2b64a493e7e5", -1) == 1);
  cJSON *m = iptv_meta("iptv:aaaaaaaa:2d3551c05d73");
  cJSON *s =
      cJSON_GetArrayItem(cJSON_GetObjectItem(cJSON_GetArrayItem(cJSON_GetObjectItem(m, "videos"), 0), "streams"), 0);
  CHECK(s && !strcmp(cJSON_GetObjectItem(s, "url")->valuestring, "http://a/4K") &&
        !cJSON_GetObjectItem(s, "behaviorHints"));
  cJSON_Delete(m);
  /* HD leaves: nobody takes its place */
  iptv_refresh_now();
  iptv_tick(0);
  answer_fetch(200, "#EXTM3U\n" CH("la1", "8K") "#EXTVLCOPT:http-user-agent=P 1\n" CH("la1", "4K"));
  CHECK(iptv_choice(LID, 0, 0, &c) && !c.favorite && !c.hidden && iptv_choice(LID, 0, 1, &c) && !c.favorite &&
        !c.hidden);
  CHECK(!iptv_meta("iptv:aaaaaaaa:2b64a493e7e5") && !iptv_channel_favorite("iptv:aaaaaaaa:2b64a493e7e5", -1));
  m = iptv_meta("iptv:aaaaaaaa:2d3551c05d73"); /* and what its server wants goes to the player as an addon's would */
  char *t = cJSON_PrintUnformatted(m);
  CHECK(t && strstr(t, "\"behaviorHints\":{\"proxyHeaders\":{\"request\":{\"User-Agent\":\"P 1\"}}}"));
  free(t);
  cJSON_Delete(m);
  cJSON_Delete(library);
  return done();
}
int main(int argc, char **argv) {
  snprintf(dir, sizeof dir, "/tmp/iptv_lists_test_%d", (int)getpid());
  mkdir(dir, 0700);
  if (argc > 1)
    return !strcmp(argv[1], "guide") ? guide_run() : !strcmp(argv[1], "race") ? race_run() : ids_run();
  /* a playlist kept from an earlier run: its file and its copy */
  char path[300];
  snprintf(path, sizeof path, "%s/iptv-lists.json", dir);
  FILE *f = fopen(path, "wb");
  fprintf(f, "[{\"id\":\"%s\",\"name\":\"Kept\",\"url\":\"http://kept.example/list.m3u?k=1\",\"at\":%ld,\"n\":9}]", LID,
          (long)time(NULL) - 13 * 3600);
  fclose(f);
  char *kept = playlist(9, 0, 1);
  char ck[40];
  snprintf(ck, sizeof ck, "iptv:%s", LID);
  cache_write(ck, (unsigned char *)kept, strlen(kept));
  free(kept);

  /* offline: nothing is asked of the network, the copy answers */
  CHECK(iptv_count() == 1);
  IptvInfo in;
  CHECK(iptv_info(0, &in) && !strcmp(in.name, "Kept") && !strcmp(in.id, LID) && in.channels == 9 &&
        in.state == IPTV_OK);
  CHECK(!iptv_info(1, &in));
  CatalogDef defs[40];
  int n = iptv_live_defs(defs, 40, "");
  CHECK(n == 3); /* News, Sport, Film */
  CHECK(!strcmp(defs[0].type, "tv") && !strcmp(defs[0].title, "News \xc2\xb7 Kept") && defs[0].skip == 1);
  CHECK(iptv_is_def(defs[0].url) && !strcmp(defs[0].url, defs[0].path) && strlen(defs[0].key) < sizeof defs[0].key);
  CHECK(!strcmp(defs[1].title, "Sport \xc2\xb7 Kept") && !strcmp(defs[2].title, "Film \xc2\xb7 Kept"));
  CHECK(fetches == 0);
  /* a phone: the list is 13 hours old, and still nobody looked at a channel. With the first one asked for it is due */
  liveTab = 1;
  iptv_only_when_asked(1);
  iptv_tick(0);
  CHECK(fetches == 0);
  iptv_catalog(defs[1].url, 0, 20, 1, on_items, NULL);
  pump();
  clear_got();
  gotCalls = 0;
  iptv_tick(0);
  CHECK(fetches == 1 && !strncmp(lastFetchUrl, "http://kept.example/", 20));
  char *same = playlist(9, 0, 1);
  answer_fetch(200, same);
  free(same);
  iptv_only_when_asked(0);
  liveTab = 0;
  fetches = 0;
  CHECK(iptv_live_defs(defs, 40, "someaddon") == 0 && iptv_live_defs(defs, 40, "iptv:nope") == 0);
  CHECK(iptv_live_defs(defs, 40, "iptv:aaaaaaaa") == 3 && iptv_live_defs(defs, 0, "") == 0);
  CHECK(iptv_live_defs(defs, 2, "") == 2); /* never past the room */
  n = iptv_live_defs(defs, 40, "");
  iptv_catalog(defs[1].url, 0, 20, 1, on_items, NULL);
  CHECK(gotCalls == 0); /* (answered on the next frame, as a network answer is) */
  pump();
  CHECK(gotCalls == 1 && got && got->n == 3 && got->total == 3 && gotMore == 0);
  CHECK(!strcmp(got->items[0].type, "tv") && !strcmp(got->items[0].name, "Chan 1") &&
        !strcmp(got->items[0].poster, "http://l/1.png") && !strcmp(got->items[0].metaLine, "Sport"));
  CHECK(!strncmp(got->items[0].id, "iptv:aaaaaaaa:", 14));
  char firstId[64];
  snprintf(firstId, sizeof firstId, "%s", got->items[0].id);
  clear_got();

  /* the channel's details carry its stream: that is how the player gets the address */
  cJSON *m = iptv_meta(firstId);
  CHECK(m != NULL);
  if (m) {
    CHECK(!strcmp(cJSON_GetObjectItem(m, "type")->valuestring, "tv"));
    cJSON *v = cJSON_GetArrayItem(cJSON_GetObjectItem(m, "videos"), 0);
    CHECK(!strcmp(cJSON_GetObjectItem(v, "id")->valuestring, firstId));
    cJSON *s = cJSON_GetArrayItem(cJSON_GetObjectItem(v, "streams"), 0);
    CHECK(!strcmp(cJSON_GetObjectItem(s, "url")->valuestring, "http://s.example/live/u/p/1.ts?t=1"));
    cJSON_Delete(m);
  }
  CHECK(iptv_meta("iptv:aaaaaaaa:000000000000") == NULL && iptv_meta("iptv:bbbbbbbb:000000000000") == NULL);
  CHECK(iptv_meta("tt0111161") == NULL);

  /* a link: fetched at once; its rows wait for it */
  unsigned gen0 = iptv_generation(), rev0 = iptv_meta_rev();
  CHECK(iptv_add_url("", "not a link") == 0 && iptv_add_url("", "ftp://x/y") == 0);
  CHECK(iptv_add_url("", "http://new.example:8080/get.php?username=u&password=p&type=m3u_plus&output=ts") == 1);
  CHECK(fetches == 1 && !strncmp(lastFetchUrl, "http://new.example:8080/get.php?", 32));
  CHECK(iptv_count() == 2 && iptv_generation() != gen0);
  CHECK(iptv_info(1, &in) && !strcmp(in.name, "new.example") && in.state == IPTV_NEW && in.refreshing);
  CHECK(iptv_add_url("", "http://new.example:8080/get.php?username=u&password=p&type=m3u_plus&output=ts") == 1 &&
        iptv_count() == 2); /* the same link: no second playlist */
  char newId[9];
  snprintf(newId, sizeof newId, "%s", in.id);
  char rowUrl[300];
  snprintf(rowUrl, sizeof rowUrl, "iptv:%s/-1", newId);
  iptv_catalog(rowUrl, 0, 20, 1, on_items, NULL);
  pump();
  CHECK(gotCalls == 0); /* still being fetched */
  n = iptv_live_defs(defs, 40, "");
  CHECK(n == 4 && !strcmp(defs[3].title, "new.example")); /* a row of all its channels until its categories are known */
  char *body = playlist(50, 0, 7);
  answer_fetch(200, body);
  free(body);
  CHECK(gotCalls == 1 && got && got->n == 20 && got->total == 20 && gotMore == 0); /* (the first page: "cached" 0) */
  clear_got();
  CHECK(iptv_info(1, &in) && in.channels == 50 && in.state == IPTV_OK && !in.refreshing);
  n = iptv_live_defs(defs, 40, "");
  CHECK(n == 6); /* Kept: 3 rows, new: 3 rows */
  CHECK(!strcmp(defs[3].title, "News \xc2\xb7 new.example"));
  /* pages: all of one category in order, a page at a time */
  int total = 0, pages = 0, skip = 0;
  for (;;) {
    iptv_catalog(defs[3].url, skip, 7, 0, on_items, NULL);
    pump();
    CHECK(gotCalls == 1 && got);
    if (!got)
      break;
    total += got->n;
    skip += got->n;
    pages++;
    int more = gotMore;
    clear_got();
    if (!more)
      break;
    CHECK(pages < 20);
  }
  CHECK(total == 17 && pages == 3); /* 0, 3, 6... 48: 17 channels */
  iptv_catalog(defs[3].url, 17, 7, 0, on_items, NULL);
  pump();
  CHECK(got && got->n == 0 && got->total == 0 && gotMore == 0); /* the end */
  clear_got();
  CHECK(iptv_generation() != gen0 && iptv_meta_rev() != rev0);

  /* ids stay through a fetch that changes the order and the addresses; the stream follows the new address */
  iptv_catalog(defs[3].url, 0, 20, 1, on_items, NULL);
  pump();
  char id0[64];
  snprintf(id0, sizeof id0, "%s", got->items[0].id);
  clear_got();
  /* Move Film to the top and Chan 8 to second place. A failed save must not alter the view. */
  CHECK(iptv_order_count(LID, -1) == 3 && iptv_order_count(LID, 2) == 3);
  CHECK(!iptv_order_move(LID, -1, 3, 0) && !iptv_order_move(LID, 0, -1, 1));
  CHECK(iptv_order_move(LID, -1, 2, 0));
  CHECK(!strcmp(iptv_order_label(LID, -1, 0), "Film"));
  CHECK(iptv_order_move(LID, 0, 2, 1));
  failWrite = 1;
  CHECK(!iptv_order_move(LID, 0, 0, 2));
  failWrite = 0;
  CHECK(iptv_live_defs(defs, 40, "") == 6 && !strncmp(defs[0].title, "Film", 4));
  iptv_catalog(defs[0].url, 1, 1, 0, on_items, NULL);
  pump();
  CHECK(got && got->n == 1 && gotMore && !strcmp(got->items[0].name, "Chan 8"));
  clear_got();
  CHECK(!strcmp(iptv_order_label(LID, 0, 0), "Chan 2"));
  CHECK(!strcmp(iptv_order_label(LID, 0, 2), "Chan 5"));
  unsigned genBefore = iptv_generation(), revBefore = iptv_meta_rev();
  iptv_refresh_now();
  iptv_tick(0);
  CHECK(fetches == 2 && !strncmp(lastFetchUrl, "http://kept.example/", 20)); /* (one at a time, the kept one first) */
  body = playlist(12, 1, 2);
  int was = writes;
  idleIs = 0.2f; /* the remote is in use: not written yet, and after a minute all the same */
  answer_fetch(200, body);
  free(body);
  iptv_tick(0);
  CHECK(writes == was);
  nowIs += 61;
  iptv_tick(1);
  CHECK(writes == was + 1);
  idleIs = 5;
  iptv_tick(1);
  CHECK(writes == was + 1);
  CHECK(!strcmp(iptv_order_label(LID, -1, 1), "News"));
  CHECK(!strcmp(iptv_order_label(LID, 0, 0), "Chan 2"));
  CHECK(!strcmp(iptv_order_label(LID, 0, 1), "Chan 8"));
  CHECK(!strcmp(iptv_order_label(LID, 0, 3), "Chan 11")); /* new, appended */
  CHECK(iptv_order_move(LID, 0, 0, 3));
  CHECK(!strcmp(iptv_order_label(LID, 0, 3), "Chan 2"));
  CHECK(iptv_order_move(LID, 0, -1, -1));
  CHECK(!strcmp(iptv_order_label(LID, 0, 0), "Chan 11"));
  CHECK(iptv_order_move(LID, -1, -1, -1));
  CHECK(!strcmp(iptv_order_label(LID, -1, 1), "Sport"));
  CHECK(fetches == 3 && !strncmp(lastFetchUrl, "http://new.example", 18));
  body = playlist(50, 1, 9);
  answer_fetch(200, body);
  CHECK(iptv_meta_rev() != revBefore); /* the addresses may have changed: details are made again */
  CHECK(iptv_generation() != genBefore); /* (a new order: the rows are made again) */
  cJSON *m2 = iptv_meta(id0);
  CHECK(m2 != NULL);
  if (m2) {
    cJSON *v = cJSON_GetArrayItem(cJSON_GetObjectItem(m2, "videos"), 0);
    cJSON *s = cJSON_GetArrayItem(cJSON_GetObjectItem(v, "streams"), 0);
    CHECK(strstr(cJSON_GetObjectItem(s, "url")->valuestring, "?t=9") != NULL);
    cJSON_Delete(m2);
  }
  free(body);

  /* a fetch that fails, or brings no playlist, keeps the copy that stands in */
  iptv_refresh_now();
  iptv_tick(0);
  answer_fetch(0, NULL);
  CHECK(iptv_info(0, &in) && in.state == IPTV_NO_ANSWER && in.channels == 12);
  iptv_tick(0);
  answer_fetch(200, "<html>Account expired</html>");
  CHECK(iptv_info(1, &in) && in.state == IPTV_NOT_A_LIST && in.channels == 50);
  iptv_catalog(defs[3].url, 0, 20, 1, on_items, NULL);
  pump();
  CHECK(got && got->n > 0);
  clear_got();
  CHECK(iptv_meta(id0) != NULL);

  /* Favorites and named folders aggregate across playlists, with source filtering. */
  IptvChoice pref = { .favorite = 1, .number = 72, .folder = "Family" };
  CHECK(iptv_customize(LID, 0, 0, &pref));
  CHECK(!iptv_customize(LID, 0, 1, &pref)); /* repeated number */
  CHECK(iptv_customize(newId, 0, 0, &pref));
  CHECK(iptv_live_defs(defs, 40, "") == 8);
  CHECK(!strcmp(defs[0].title, "Favorites") && !strcmp(defs[1].title, "Family"));
  iptv_catalog(defs[0].url, 0, 1, 0, on_items, NULL);
  pump();
  CHECK(got && got->n == 1 && gotMore && !strncmp(got->items[0].name, "72 · ", 6));
  char protectedId[64];
  snprintf(protectedId, sizeof protectedId, "%s", got->items[0].id);
  clear_got();
  iptv_catalog(defs[1].url, 1, 1, 0, on_items, NULL);
  pump();
  CHECK(got && got->n == 1 && !gotMore && strstr(got->items[0].id, newId));
  clear_got();
  { /* a channel by its id: its category and playlist, a favourite made and undone with its number and folder kept */
    char group[64], list[64];
    IptvChoice was;
    CHECK(iptv_channel_facts(protectedId, group, sizeof group, list, sizeof list) && *list);
    CHECK(!iptv_channel_facts("iptv:aaaaaaaa:000000000000", group, sizeof group, list, sizeof list) && !*list);
    CHECK(iptv_channel_favorite(protectedId, -1) == 1 && iptv_channel_favorite(protectedId, 0) == 0);
    CHECK(iptv_choice(LID, 0, 0, &was) && !was.favorite && was.number == 72 && *was.folder);
    CHECK(iptv_channel_favorite(protectedId, -1) == 0 && iptv_channel_favorite(protectedId, 1) == 1);
    CHECK(iptv_choice(LID, 0, 0, &was) && was.favorite && was.number == 72);
    CHECK(!iptv_channel_favorite("tt0111161", 1));
  }
  CHECK(iptv_live_defs(defs, 40, "iptv:aaaaaaaa") == 5);
  pref.hidden = 1;
  CHECK(iptv_customize(LID, 0, 0, &pref));
  CHECK(iptv_live_defs(defs, 40, "iptv:aaaaaaaa") == 3);
  iptv_catalog(defs[0].url, 0, 10, 0, on_items, NULL);
  pump();
  CHECK(got && got->n == 3 && strcmp(got->items[0].id, protectedId));
  clear_got();
  pref.hidden = 0;
  CHECK(iptv_customize(LID, 0, 0, &pref));
  IptvChoice category = { .hidden = 1 };
  CHECK(iptv_customize(LID, -1, 0, &category));
  CHECK(iptv_live_defs(defs, 40, "iptv:aaaaaaaa") == 2);
  category.hidden = 0;
  CHECK(iptv_customize(LID, -1, 0, &category));
  CHECK(iptv_live_defs(defs, 40, "") == 8);
  CHECK(!iptv_pin(LID, IPTV_PIN_SET, "123"));
  CHECK(iptv_pin(LID, IPTV_PIN_SET, "4862"));
  CHECK(iptv_info(0, &in) && in.locked && in.protectedList);
  CHECK(!iptv_allowed(protectedId) && !iptv_meta(protectedId));
  {
    char group[64], list[64];
    CHECK(!iptv_channel_facts(protectedId, group, sizeof group, list, sizeof list) && !*group && !*list);
    CHECK(!iptv_channel_favorite(protectedId, 0));
  }
  CHECK(!iptv_order_count(LID, -1) && !iptv_customize(LID, 0, 0, &pref));
  CHECK(!iptv_live_defs(defs, 40, "iptv:aaaaaaaa"));
  iptv_catalog(defs[1].url, 0, 10, 0, on_items, NULL);
  pump();
  CHECK(got && got->n == 1 && strstr(got->items[0].id, newId));
  clear_got();
  iptv_remove(LID);
  CHECK(iptv_count() == 2);
  CHECK(!iptv_pin(LID, IPTV_PIN_UNLOCK, "4861"));
  CHECK(iptv_pin(LID, IPTV_PIN_UNLOCK, "4862") && iptv_allowed(protectedId));
  CHECK(iptv_pin(LID, IPTV_PIN_LOCK, NULL) && !iptv_allowed(protectedId));
  CHECK(iptv_pin(LID, IPTV_PIN_REMOVE, "4862") && iptv_allowed(protectedId));

  /* Guide with a UTC timestamp and a timezone offset, out of order. */
  const char *xml = "<tv><programme channel='abc' start='20300101110000 +0100' stop='20300101110000 +0000'>"
                    "<title lang='en'>Sport</title></programme>"
                    "<programme start='20300101090000 +0000' channel='abc' stop='20300101100000 +0000'>"
                    "<title>Arts &amp; culture</title></programme></tv>";
  time_t sample = 1893490200; /* 2030-01-01 09:30 UTC */
  IptvGuide *guide = iptv_guide_read((const unsigned char *)xml, strlen(xml), sample);
  char schedule[256];
  CHECK(iptv_schedule(guide, "abc", sample, schedule, sizeof schedule, 3) == 2);
  CHECK(strstr(schedule, "Arts & culture") && strstr(schedule, "Sport") &&
        strstr(schedule, "Arts & culture") < strstr(schedule, "Sport"));
  CHECK(!iptv_schedule(guide, "xyz", sample, schedule, sizeof schedule, 3));
  CHECK(iptv_schedule(guide, "abc", sample + 3600, schedule, sizeof schedule, 3) == 1);
  IptvShow shows[4];
  CHECK(iptv_guide_shows(guide, "abc", sample, shows, 4) == 2);
  CHECK(!strcmp(shows[0].title, "Arts & culture") && shows[0].start == sample - 1800 && shows[0].stop == sample + 1800);
  CHECK(!strcmp(shows[1].title, "Sport") && shows[1].start == shows[0].stop && shows[1].stop == sample + 5400);
  CHECK(iptv_guide_shows(guide, "abc", sample, shows, 1) == 1);
  CHECK(iptv_guide_shows(guide, "abc", sample + 1800, shows, 4) == 1 && !strcmp(shows[0].title, "Sport"));
  CHECK(!iptv_guide_shows(guide, "ab", sample, shows, 4) && !iptv_guide_shows(NULL, "abc", sample, shows, 4));
  iptv_guide_free(guide);
  CHECK(!iptv_guide_read((const unsigned char *)xml, 60, sample));
  { /* ids that differ in their capitals only; an empty title before the one that says something */
    static const char *const X =
        "<tv><programme channel='LA1.es' start='20300101090000' stop='20300101100000'><title/><title>One</title>"
        "</programme><programme channel='La2.es' start='20300101090000' stop='20300101100000'><title></title>"
        "<title lang='es'>Two</title></programme><programme channel='LA2.ES' start='20300101091000' "
        "stop='20300101100000'><title>Other</title></programme><programme channel='m' start='20300101090000' "
        "stop='20300101100000'><title/></programme></tv>";
    guide = iptv_guide_read((const unsigned char *)X, strlen(X), sample);
    CHECK(iptv_guide_shows(guide, "la1.ES", sample, shows, 4) == 1 && !strcmp(shows[0].title, "One"));
    CHECK(iptv_guide_shows(guide, "La2.es", sample, shows, 4) == 1 && !strcmp(shows[0].title, "Two"));
    CHECK(iptv_guide_shows(guide, "LA2.ES", sample, shows, 4) == 1 && !strcmp(shows[0].title, "Other"));
    CHECK(iptv_guide_shows(guide, "la2.es", sample, shows, 4) == 1); /* (one of them, never both mixed) */
    CHECK(!iptv_guide_shows(guide, "m", sample, shows, 4) && !iptv_guide_shows(guide, "la", sample, shows, 4));
    iptv_guide_free(guide);
    size_t pn = 0;
    unsigned char *pack = iptv_guide_pack((const unsigned char *)X, strlen(X), 4096, &pn), *twice;
    CHECK(pack && pn < strlen(X) && (guide = iptv_guide_read(pack, pn, sample)) != NULL);
    CHECK(iptv_guide_shows(guide, "La1.es", sample, shows, 4) == 1);
    iptv_guide_free(guide);
    size_t tn = 0;
    CHECK((twice = iptv_guide_pack(pack, pn, 4096, &tn)) && tn == pn &&
          !memcmp(twice, pack, pn)); /* (gzip as it came) */
    CHECK(!iptv_guide_pack((const unsigned char *)X, strlen(X), 40, &tn) && !iptv_guide_pack(pack, pn, 40, &tn));
    free(twice);
    free(pack);
  }
  /* what guides out there hold: numeric references, CDATA, times without seconds or with a named zone, gzip */
  const char *wild = "<tv><programme start='203001010900' stop='20300101110000 UTC' channel='a&#38;b'>"
                     "<title>Don&#039;t &#x4C;ook &#233;t&#xE9; &#8364; &#0; &#xD800; &#38</title>"
                     "<desc lang='en'> Caf&#233; &amp; more </desc></programme>"
                     "<programme start='20300101110000 -0130' stop='20300101160000 GMT' channel='a&amp;b'>"
                     "<title><![CDATA[Tom & Jerry <live> &amp;]]></title>"
                     "<desc><![CDATA[<b>&amp;]]></desc></programme></tv>";
  for (int gz = 0; gz < 2; gz++) {
    unsigned char packed[2000];
    size_t pn = strlen(wild);
    memcpy(packed, wild, pn);
    if (gz) { /* (cut in two gzip members, one after the other) */
      size_t half = pn / 2, o = 0;
      for (int k = 0; k < 2; k++) {
        z_stream z;
        memset(&z, 0, sizeof z);
        CHECK(deflateInit2(&z, 6, Z_DEFLATED, 16 + MAX_WBITS, 8, Z_DEFAULT_STRATEGY) == Z_OK);
        z.next_in = (Bytef *)(uintptr_t)(wild + (k ? half : 0));
        z.avail_in = (uInt)(k ? pn - half : half);
        z.next_out = packed + o;
        z.avail_out = (uInt)(sizeof packed - o);
        CHECK(deflate(&z, Z_FINISH) == Z_STREAM_END);
        o = sizeof packed - z.avail_out;
        deflateEnd(&z);
      }
      pn = o;
    }
    guide = iptv_guide_read(packed, pn, sample);
    CHECK(iptv_guide_shows(guide, "a&b", sample, shows, 4) == 2);
    CHECK(!strcmp(shows[0].title, "Don't Look \xc3\xa9t\xc3\xa9 \xe2\x82\xac &#0; &#xD800; &#38"));
    CHECK(shows[0].start == sample - 1800 && shows[0].stop == sample + 5400);
    CHECK(!strcmp(shows[1].title, "Tom & Jerry <live> &amp;") && shows[1].start == sample + 10800);
    char said[64];
    CHECK(iptv_guide_desc(guide, "a&b", shows[0].start, said, sizeof said) && !strcmp(said, "Caf\xc3\xa9 & more "));
    CHECK(iptv_guide_desc(guide, "a&b", shows[1].start, said, sizeof said) && !strcmp(said, "<b>&amp;"));
    CHECK(iptv_guide_desc(guide, "a&b", shows[1].start, said, 4) && !strcmp(said, "<b>"));
    CHECK(!iptv_guide_desc(guide, "a&b", shows[1].start + 1, said, sizeof said) && !*said);
    CHECK(!iptv_guide_desc(guide, "b", shows[1].start, said, sizeof said));
    iptv_guide_free(guide);
  }
  for (int k = 0; k < 3000; k++) { /* every time as timegm reads it, whatever the date and the zone */
    time_t at = (time_t)(((unsigned long long)k * 2654435761u) % 7000000000ull) + 86400, till = at + 60,
           off = (k % 29 - 14) * 3600, local = at + off;
    char st[40], en[40], one[300];
    strftime(st, sizeof st, "%Y%m%d%H%M%S", gmtime(&local));
    strftime(en, sizeof en, "%Y%m%d%H%M%S", gmtime(&till));
    snprintf(one, sizeof one, "<programme start='%s %c%02d00' stop='%s' channel='c'><title>x</title></programme>", st,
             off < 0 ? '-' : '+', abs((int)(off / 3600)), en);
    guide = iptv_guide_read((const unsigned char *)one, strlen(one), at - 5);
    CHECK(iptv_guide_shows(guide, "c", at - 5, shows, 4) == 1 && shows[0].start == at && shows[0].stop == till);
    iptv_guide_free(guide);
  }
  sieve_tests(sample);
  guide_forms(sample);
  CHECK(!iptv_guide_set(LID, "file:///test.xml"));
  CHECK(iptv_guide_set(LID, "https://tv.example/guide.xml"));
  CHECK(guide_asks(1) == 1 && !strcmp(guideUrl, "https://tv.example/guide.xml"));
  time_t now = time(NULL), end = now + 3600, start = now - 60;
  char a[40], b[40], program[512];
  strftime(a, sizeof a, "%Y%m%d%H%M%S", gmtime(&start));
  strftime(b, sizeof b, "%Y%m%d%H%M%S", gmtime(&end));
  snprintf(program, sizeof program, "<tv><programme start='%s' stop='%s' channel='c11'>"
           "<title>Local news</title></programme></tv>", a, b);
  answer_guide(200, program);
  guide_wait();
  CHECK(iptv_info(0, &in) && in.guideState == 2);
  /* the address changed while the last one is read: that guide is dropped, and the new one is waited for */
  CHECK(iptv_guide_set(LID, "https://tv.example/old.xml"));
  answer_guide(200, program);
  CHECK(iptv_guide_set(LID, "https://tv.example/guide.xml"));
  guide_wait();
  CHECK(iptv_info(0, &in) && in.guideState == 1);
  answer_guide(200, "<tv></tv>");
  guide_wait();
  CHECK(iptv_info(0, &in) && in.guideState == -1);
  int asked = guide_asks(0);
  iptv_tick(0);
  CHECK(guide_asks(0) == asked); /* (a guide that failed: not again on the next frame) */
  CHECK(iptv_guide_set(LID, "https://tv.example/guide.xml"));
  answer_guide(200, program);
  guide_wait();
  CHECK(iptv_info(0, &in) && in.guideState == 2);
  Item channel;
  CHECK(iptv_item(LID, 0, 0, &channel) && strstr(channel.description, "Local news"));
  CHECK(iptv_programme(LID, 0, 0, 0, schedule, sizeof schedule) && strstr(schedule, "Local news"));
  CHECK(!iptv_programme(LID, 0, 0, 1, schedule, sizeof schedule));
  CHECK(iptv_channel_shows(channel.id, now, shows, 4) == 1 && !strcmp(shows[0].title, "Local news") &&
        shows[0].start == start && shows[0].stop == end);
  CHECK(!iptv_channel_shows(channel.id, end, shows, 4) && !iptv_channel_shows("iptv:00000000:x", now, shows, 4));
  CHECK(iptv_guide_set(LID, ""));
  CHECK(iptv_item(LID, 0, 0, &channel) && !strstr(channel.description, "Local news"));
  CHECK(!iptv_channel_shows(channel.id, now, shows, 4));

  /* an Xtream login becomes its M3U address */
  CHECK(iptv_add_xtream("", "", "me", "pw") == 0 && iptv_add_xtream("", "tv.example", "", "pw") == 0);
  CHECK(iptv_add_xtream("Mine", "tv.example:25461", "me", "p w") == 1);
  CHECK(iptv_count() == 3);
  CHECK(!strcmp(lastFetchUrl, "http://tv.example:25461/get.php?username=me&password=p%20w&type=m3u_plus&output=ts"));
  CHECK(iptv_add_xtream("Over", "x.example", "u", "p") == -1); /* the most playlists */
  CHECK(iptv_add_url("", "http://over.example/l.m3u") == -1);

  /* the phone page: checked on its thread, added by the main thread */
  CHECK(iptv_from_phone("m3u\nName\nhttp://phone.example/l.m3u") == -2); /* (no room: three are kept) */
  iptv_phone_ready();
  CHECK(httpHandler != NULL);
  char delId[9];
  CHECK(iptv_info(2, &in));
  snprintf(delId, sizeof delId, "%s", in.id);
  unsigned wr0 = (unsigned)writesEmpty;
  iptv_remove(delId);
  CHECK(iptv_count() == 2 && writesEmpty == (int)wr0 + 1); /* its copy is emptied */
  CHECK(iptv_from_phone("") == 0 && iptv_from_phone("m3u\nN\nftp://x/y") == 0 &&
        iptv_from_phone("xtream\nN\nh\n\np") == 0);
  CHECK(iptv_from_phone("other\nN\nhttp://x/y") == 0 && iptv_from_phone(NULL) == 0);
  CHECK(iptv_from_phone("m3u\r\nPhone list\r\nhttp://phone.example/l.m3u\r\n") == 1);
  unsigned pg = iptv_phone_generation();
  iptv_tick(0);
  CHECK(iptv_phone_generation() == pg + 1 && iptv_count() == 3 && iptv_info(2, &in) && !strcmp(in.name, "Phone list"));
  iptv_remove(in.id);
  CHECK(iptv_from_phone("xtream\nFrom phone\nphone.example:99\nu\np") == 1);
  iptv_tick(0);
  CHECK(iptv_count() == 3 && iptv_info(2, &in) && !strcmp(in.name, "From phone"));
  CHECK(strstr(lastFetchUrl, "http://phone.example:99/get.php?username=u&password=p&") != NULL);
  /* an Xtream list over 16 MiB: the network gives its start (one byte over), and the first channels are kept and
     shown as such, rather than the whole list refused as "Could not reach it" */
  CHECK(lastMaxBody == IPTV_MAX_BYTES + 1);
  {
    size_t cap = IPTV_MAX_BYTES + 1, o = 0;
    char *big = malloc(cap + 1), pad[1001];
    memset(pad, 'a', 1000);
    pad[1000] = 0;
    if (big) {
      o = (size_t)snprintf(big, cap + 1, "#EXTM3U\n");
      for (int i = 0; o < cap; i++) {
        char e[1200];
        int k =
            snprintf(e, sizeof e,
                     "#EXTINF:-1 tvg-logo=\"http://l/%s.png\" group-title=\"Big\",Big %d\nhttp://b/%d.ts\n", pad, i, i);
        size_t take = o + (size_t)k > cap ? cap - o : (size_t)k;
        memcpy(big + o, e, take);
        o += take;
      }
      big[o] = 0; /* (cut inside an entry, as a transfer stopped at the limit) */
      answer_fetch(200, big);
      free(big);
      CHECK(iptv_info(2, &in) && in.state == IPTV_OK && in.truncated && in.channels > 10000 &&
            in.channels < IPTV_MAX_CHANNELS);
    }
  }

  /* a page pulled down asks for the playlists again, not twice in half a minute */
  int pulls = fetches;
  iptv_pulled();
  iptv_tick(0);
  CHECK(fetches == pulls + 1);
  while (fetchCb) {
    answer_fetch(0, NULL);
    iptv_tick(0);
  }
  pulls = fetches;
  iptv_pulled();
  iptv_tick(0);
  CHECK(fetches == pulls);
  nowIs += 31;
  iptv_pulled();
  iptv_tick(0);
  CHECK(fetches == pulls + 1);
  while (fetchCb) {
    answer_fetch(0, NULL);
    iptv_tick(0);
  }

  /* removal: the channel is gone with its playlist */
  iptv_remove(LID);
  CHECK(iptv_count() == 2 && iptv_meta(firstId) == NULL);
  iptv_remove("zzzzzzzz");
  CHECK(iptv_count() == 2);

  /* what is kept holds the addresses, in a file of its own; the store (state.json) was never given any */
  CHECK(storeSets == 0);
  f = fopen(path, "rb");
  char buf[4000] = "";
  size_t got_n = f ? fread(buf, 1, sizeof buf - 1, f) : 0;
  if (f)
    fclose(f);
  buf[got_n] = 0;
  CHECK(strstr(buf, "http://phone.example:99/get.php") != NULL && !strstr(buf, "kept.example"));
  unlink(path);
  rmdir(dir);
  if (argc < 2) { /* the module again from its start, with what another run left */
    fails += system_self(argv[0], "guide");
    fails += system_self(argv[0], "ids");
    fails += system_self(argv[0], "race");
  }
  if (fails) {
    fprintf(stderr, "%d check(s) failed\n", fails);
    return 1;
  }
  printf("iptv lists: all checks passed\n");
  return 0;
}

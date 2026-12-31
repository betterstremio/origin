/* Which file of a P2P stream plays (core/p2p.c): the engine is a table here, whose files the test sets. */
#undef SB_P2P_DISK_ONLY
#define SB_P2P_DISK_ONLY 1 /* (nothing of a running app in /tmp is swept) */
#include "core/p2p.c"

static sbe_file list[2000];
static int nlist, streamed;
static int fake_files(const char *ih, sbe_file *out, int max) {
  (void)ih;
  for (int i = 0; i < nlist && i < max; i++)
    out[i] = list[i];
  return nlist;
}
static int fake_open(const char *magnet, const char *ih) {
  (void)magnet;
  (void)ih;
  return 0;
}
static int fake_stream(const char *ih, uint32_t idx, char *url, int cap) {
  (void)ih;
  streamed = (int)idx;
  snprintf(url, (size_t)cap, "http://127.0.0.1:1/%u", idx);
  return 1;
}
static const char *fake_error(const char *ih) {
  (void)ih;
  return "";
}
static int fake_stats(sbe_stats *out) {
  (void)out;
  return -1;
}
static uint64_t down, up;
static void fake_limits(uint64_t a, uint64_t b) {
  down = a;
  up = b;
}
static void fake_remove(const char *ih) {
  (void)ih;
}
static void fake_remove_all(void) {}
static void fake_window(uint64_t b) {
  (void)b;
}
static const sbe_api FAKE = { .files = fake_files,
                              .open = fake_open,
                              .stream = fake_stream,
                              .error = fake_error,
                              .stats = fake_stats,
                              .limits = fake_limits,
                              .remove = fake_remove,
                              .remove_all = fake_remove_all,
                              .window = fake_window };

/* ---- the rest of the app ---- */
VidState video_state(void) {
  return VID_PLAYING;
}
static const char *server = "", *ownToo = "false";
const char *store_get(const char *k, const char *d) {
  return !strcmp(k, "lanStream") ? server : !strcmp(k, "lanStreamOwn") ? ownToo : d;
}
static NetCb asked;
static char askedUrl[200];
static int cancelled, told;
unsigned net_get_timeout(const char *url, int ms, NetCb cb, void *ud) {
  (void)ms;
  (void)ud;
  asked = cb;
  snprintf(askedUrl, sizeof askedUrl, "%s", url);
  return 7;
}
void net_cancel(unsigned id) {
  cancelled += id == 7;
}
void toast(const char *msg, int ms, const char *key) {
  (void)msg;
  (void)ms;
  (void)key;
  told++;
}
const char *store_data_dir(void) {
  return "/nonexistent";
}
long cache_cap_bytes(void) {
  return 0;
}
long cache_kept_bytes(void) {
  return 0;
}
int plat_mem_total_mb(void) {
  return 4096;
}
int plat_mem_free_mb(void) {
  return 2048;
}
void plat_thread_background(int n) {
  (void)n;
}
int usb_cache_on(UsbDrive *d) {
  (void)d;
  return 0;
}
int usb_drive(UsbDrive *d) {
  (void)d;
  return 0;
}
unsigned usb_serial(void) {
  return 0;
}
void usb_pump(void) {}
void usb_shutdown(void) {}
const char *T(const char *s) {
  return s;
}
const char *T1(const char *s, const char *k, const char *v) {
  (void)k;
  (void)v;
  return s;
}
const char *T2(const char *s, const char *k, const char *v, const char *l, const char *w) {
  (void)k;
  (void)v;
  (void)l;
  (void)w;
  return s;
}

static int failed;
static void on_stream(void *ud, const char *url, const char *err, uint64_t size, P2pBackend kind) {
  (void)ud;
  (void)size;
  (void)kind;
  if (!url)
    fprintf(stderr, "     (%s)\n", err);
}
/* the file that plays when the addon names `want` (-1: none), or -1 */
static int played(const char *want) {
  char url[200];
  streamed = -1;
  snprintf(url, sizeof url, "p2p://0123456789abcdef0123456789abcdef01234567/%s?", want);
  p2p_resolve_local(url, on_stream, NULL);
  for (int i = 0; i < 4 && R.on; i++)
    p2p_pump();
  p2p_player_closed();
  return streamed;
}
static void check(const char *name, int got, int want) {
  printf("%s %s\n", got == want ? "ok  " : "FAIL", name);
  if (got != want)
    printf("     file %d, not %d\n", got, want);
  failed += got != want;
}
static void pack(int n, const char *ext) {
  nlist = n;
  for (int i = 0; i < n; i++) {
    snprintf(list[i].path, sizeof list[i].path, "Pack/Episode %04d%s", i + 1, ext);
    list[i].size = 300000000u + (uint64_t)(i == 7) * 1000;
  }
}

/* a streaming server on the local network, and what plays when it is away */
static char gave[SB_URL_MAX];
static int answers;
static void on_any(void *ud, const char *url, const char *err, uint64_t size, P2pBackend kind) {
  (void)ud;
  (void)err;
  (void)size;
  answers++;
  snprintf(gave, sizeof gave, "%s%s", kind == P2P_LAN ? "server " : "here ", url ? url : "");
}
static void ask_for(const char *own) {
  static const char *const URL = "p2p://0123456789abcdef0123456789abcdef01234567/3?";
  ownToo = own;
  asked = NULL;
  gave[0] = 0;
  answers = told = cancelled = 0;
  p2p_resolve(URL, on_any, NULL);
}
static void run_here(void) {
  for (int i = 0; i < 4 && R.on; i++)
    p2p_pump();
}
static void server_away(void) {
  static const char *const THERE = "server http://192.168.1.5:11470/0123456789abcdef0123456789abcdef01234567/3";
  pack(12, ".mkv");
  server = "192.168.1.5:11470";
  ask_for("false");
  check("switched off: the server is not asked first", !asked && !strcmp(gave, THERE), 1);
  ask_for("true");
  check("switched on: it is", asked && !answers && !strcmp(askedUrl, "http://192.168.1.5:11470/heartbeat"), 1);
  asked(404, NULL, 0, NULL);
  check("any answer: it plays the stream", answers == 1 && !told && !strcmp(gave, THERE), 1);
  ask_for("true");
  asked(0, NULL, 0, NULL);
  run_here();
  check("no answer: the engine here does, and that is said",
        answers == 1 && told == 1 && !strcmp(gave, "here http://127.0.0.1:1/3"), 1);
  p2p_player_closed();
  ask_for("true");
  p2p_player_closed();
  asked(-1, NULL, 0, NULL);
  run_here();
  check("the player closed meanwhile: nothing plays", cancelled == 1 && !answers && !told && !R.on, 1);
  ask_for("true");
  p2p_resolve("p2p://0123456789abcdef0123456789abcdef01234567/5?", on_any, NULL); /* (another source meanwhile) */
  asked(-1, NULL, 0, NULL); /* the first question's end comes after the second was asked */
  asked(0, NULL, 0, NULL);
  run_here();
  check("another source chosen while it is asked: that one plays",
        cancelled == 1 && answers == 1 && told == 1 && !strcmp(gave, "here http://127.0.0.1:1/5"), 1);
  p2p_player_closed();
  ask_for("true");
  asked(0, NULL, 0, NULL);
  asked(0, NULL, 0, NULL); /* (a second word on the same question) */
  check("one question, one engine", told, 1);
  p2p_player_closed();
  server = "";
}

int main(void) {
  E = &FAKE;
  ENG_SET(ENG_ON);
  __atomic_store_n(&cleaning, 0, __ATOMIC_RELEASE);
  pack(24, ".mkv");
  check("an episode of a season", played("3"), 3);
  check("no file named: the largest video", played(""), 7);
  check("a file the pack does not have: none, not another episode", played("30"), -1);
  pack(1100, ".mkv");
  check("episode 1000 of a series in one stream", played("999"), 999);
  check("... its last", played("1099"), 1099);
  check("... one past it", played("1100"), -1);
  static const char *const ext[] = { ".wmv", ".m2ts", ".mpg", ".flv", ".ogm", ".rmvb" };
  for (unsigned i = 0; i < sizeof ext / sizeof *ext; i++) {
    char name[60];
    pack(12, ext[i]);
    snprintf(name, sizeof name, "an episode of a pack of %s files", ext[i]);
    check(name, played("3"), 3);
  }
  /* a paused film stops giving after five minutes, and gives again when it plays */
  memset(&A, 0, sizeof A);
  snprintf(A.ih, sizeof A.ih, "x");
  limits_set();
  int full = (int)up;
  double t = 1000;
  rest_watch(t, VID_PLAYING);
  for (int i = 0; i < 299; i++)
    rest_watch(++t, VID_PAUSED);
  check("paused for a while: sends as before", (int)up, full);
  for (int i = 0; i < 3; i++)
    rest_watch(++t, VID_PAUSED);
  check("paused for five minutes: almost nothing", (int)up, 16 * 1024);
  A.size = 7200ull * 1048576;
  for (int i = 0; i < 20; i++)
    p2p_pace(1, 0, 7200, 60); /* (the pace changes as it starts again) */
  check("a new pace keeps the rest", (int)up, 16 * 1024);
  check("... and takes its own cap", (int)down, 2 * 1048576);
  rest_watch(++t, VID_PLAYING);
  check("plays again: sends as before", (int)up, full);
  check("... at the pace it had", (int)down, 2 * 1048576);
  for (int i = 0; i < 2000; i++)
    rest_watch(++t, i % 200 ? VID_PAUSED : VID_BUFFERING);
  check("short pauses are no rest", (int)up, full);
  for (int i = 0; i < 2000; i++)
    rest_watch(++t, VID_IDLE);
  check("a film in another player app is no pause", (int)up, full);
  server_away();
  puts(failed ? "p2p: FAILED" : "p2p: all passed");
  return failed != 0;
}

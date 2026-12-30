/* For You's requests (core/recs.c): a web page in place of TMDB's answer is counted as a failure and not kept, and one
   an older version kept is asked for again. */
#include "core/recs.c"

static int fails;
#define CHECK(c)                                           \
  do {                                                     \
    if (!(c)) {                                            \
      fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); \
      fails++;                                             \
    }                                                      \
  } while (0)
static char *disk; /* the one file of the cache */
unsigned char *cache_read(const char *k, long age, size_t *n) {
  if (!disk)
    return NULL;
  *n = strlen(disk);
  return (unsigned char *)strdup(disk);
}
void cache_write(const char *k, const unsigned char *d, size_t n) {
  free(disk);
  disk = strndup((const char *)d, n);
}
/* ---- what recs.c names and these requests never reach ---- */
float app_idle(void) {
  return 0;
}
static double clk = 1;
double app_now(void) {
  return clk;
}
int app_splash_done;
int form_touch(void) {
  return 0;
}
const char *T(const char *s) {
  return s;
}
const char *T2(const char *en, const char *k1, const char *v1, const char *k2, const char *v2) {
  return en;
}
const char *Tn(const char *en, long n) {
  return en;
}
const char *i18n_lang(void) {
  return "en";
}
void i18n_lock(void) {}
void i18n_unlock(void) {}
cJSON *lib_all(void) {
  return NULL;
}
int lib_seen(const cJSON *lit) {
  return 0;
}
unsigned lib_version(void) {
  return 0;
}
int net_host_blocked(void) {
  return 0;
}
int plat_mem_total_mb(void) {
  return 4096;
}
void plat_thread_background(int n) {}
const char *plat_ui_locale(void) {
  return "en";
}
const char *plat_country(void) {
  return "US";
}
int prof_scope(char *out, size_t cap) {
  *out = 0;
  return 0;
}
cJSON *store_branch(const char *key, int array) {
  return NULL;
}
const char *store_data_dir(void) {
  return ".";
}
const char *store_get(const char *k, const char *def) {
  return def;
}
cJSON *store_node(const char *k) {
  return NULL;
}
void store_remove(const char *k) {}
unsigned store_serial(void) {
  return 0;
}
void store_set(const char *k, const char *v) {}
int store_set_node(const char *k, cJSON *n) {
  cJSON_Delete(n);
  return 1;
}
int tmdb_has_key(void) {
  return 1;
}
static struct {
  NetCb cb;
  void *ud;
  char path[40];
} asked[8]; /* on their way */
static int nasked, sent;
unsigned tmdb_request(const char *path, NetCb cb, void *ud) {
  asked[nasked].cb = cb;
  asked[nasked].ud = ud;
  snprintf(asked[nasked++].path, sizeof asked[0].path, "%s", path);
  sent++;
  return 1;
}

static int read_n;
/* a title TMDB fails at: its place in the row goes to the next one, and it is not asked about again in this run */
static void failing_title(void) {
  static PB b;
  static RecCand c[2];
  static Need need[4];
  c[0].kind = c[1].kind = 'm';
  c[0].tmdb = 7;
  c[1].tmdb = 8;
  b.c[0].c = &c[0];
  b.c[1].c = &c[1];
  b.nbill = b.nc = 2;
  rs.pb = &b;
  rs.need = need;
  pb_wave();
  CHECK(rs.nneed == 2);
  got_ext(0, 500, NULL, 0, NULL);
  static const char ID[] = "{\"imdb_id\":\"tt0000008\"}";
  got_ext(1, 200, (const unsigned char *)ID, sizeof ID - 1, NULL);
  pb_wave();
  CHECK(rs.nneed == 0 && b.c[0].flags & CF_NOID && b.c[1].imdb == 8);
  memset(&rs, 0, sizeof rs);
}
/* every request on its way gets this answer; what the run is given is counted by status */
static int given(int status) {
  int n = nasked, got = 0;
  nasked = 0;
  for (int i = 0; i < n; i++)
    asked[i].cb(status, (const unsigned char *)"{}", 2, asked[i].ud);
  while (inH) {
    Msg *m = msg_take();
    got += m->status == status;
    msg_free(m);
  }
  return got;
}
/* TMDB says "too many": nothing is lost, and it is left alone for longer each time */
static void busy(void) {
  for (int i = 0; i < 5; i++) {
    char p[40];
    snprintf(p, sizeof p, "/movie/%d", i);
    want_add(gen_now(), i, 0, p);
  }
  clk = 100;
  pump_wants();
  int n = sent;
  CHECK(n >= 3 && n <= 5);
  CHECK(given(429) == 0); /* (the run is not told: they are asked again) */
  double wait = 0;
  for (int turn = 0; turn < 2; turn++) {
    double t0 = clk;
    pump_wants();
    CHECK(sent == n);
    while (sent == n && clk < t0 + 60) {
      clk += 0.5;
      pump_wants();
    }
    CHECK(clk - t0 > wait);
    wait = clk - t0;
    CHECK(given(429) == 0);
    n = sent;
  }
  clk += 60;
  int all = 0;
  for (int i = 0; i < 9 && all < 5; i++) {
    pump_wants();
    all += given(200);
  }
  CHECK(all == 5 && !wH && !inflight);
  /* one that is always turned away is given up in the end */
  want_add(gen_now(), 0, 0, "/movie/9");
  n = sent;
  for (all = 0; !all && sent < n + 20; clk += 60) {
    pump_wants();
    all = given(429);
  }
  CHECK(all == 1 && sent == n + BUSY_TRIES && !wH && !inflight);
  busyTill = busyFor = 0;
}
static void answer(int tag, const char *b, int status) { /* what TMDB says to a request */
  Msg *m = calloc(1, sizeof *m);
  m->type = MG_RESP;
  m->status = status;
  m->gen = gen_now();
  m->tag = tag;
  m->body = (void *)strdup(b);
  m->len = strlen(b);
  msg_post(m);
}
static void ask(const char *b) {
  static RunCfg cfg;
  static RecSeedX X[1];
  static RecCand rb[RECS_LIST], sb[RECS_LIST];
  Req r = { "/movie/550?append_to_response=keywords", "recs:seed:m550", RECS_AGE_SEED };
  memset(&st, 0, sizeof st);
  memset(&rs, 0, sizeof rs);
  cfg.seeds[0].tk = 'm';
  rs.c = &cfg;
  rs.X = X;
  rs.rb = rb;
  rs.sb = sb;
  answer(0, b, 200);
  CHECK(fetch(gen_now(), &r, 1, got_seed, NULL, 0));
  read_n = rs.okS[0];
  while (inH) /* (not asked for: nobody took the answer) */
    msg_free(msg_take());
}
#define SEED                                                                                   \
  "{\"id\":550,\"title\":\"Fight Club\",\"release_date\":\"1999-10-15\",\"vote_average\":8.4," \
  "\"vote_count\":30000,\"genres\":[{\"id\":18}],\"external_ids\":{\"imdb_id\":\"tt0137523\"}}"
int main(void) {
  ask("<html>Service busy</html>");
  CHECK(st.requests == 1 && st.tfail == 1 && st.fails == 1 && !read_n && !disk);
  ask(SEED);
  CHECK(st.requests == 1 && st.tfail == 0 && read_n && disk);
  ask(SEED);
  CHECK(st.requests == 0 && st.cached == 1 && read_n);
  free(disk);
  disk = strdup("<html>Service busy</html>"); /* (an older version's) */
  ask(SEED);
  CHECK(st.requests == 1 && st.cached == 0 && read_n && disk[0] == '{');
  free(disk);
  disk = NULL;
  /* a filter's page to everything: the run stops after six, as with no answer at all */
  Req many[9];
  for (int i = 0; i < 9; i++) {
    many[i] = (Req){ "/movie/550", NULL, 0 };
    answer(i, "<html>Sign in to this network</html>", 200);
  }
  memset(&st, 0, sizeof st);
  CHECK(!fetch(gen_now(), many, 9, got_seed, NULL, 0) && st.requests == 6);
  /* the key is no good any more: the first answer says it for all, and so does Settings */
  char said[200];
  recs_status(said, sizeof said);
  CHECK(!strncmp(said, "On.", 3));
  while (inH)
    msg_free(msg_take());
  for (int i = 0; i < 9; i++)
    answer(i, "{\"status_code\":7,\"status_message\":\"Invalid API key\",\"success\":false}", 401);
  memset(&st, 0, sizeof st);
  CHECK(!fetch(gen_now(), many, 9, got_seed, NULL, 0) && st.requests == 1);
  recs_status(said, sizeof said);
  CHECK(!strcmp(said, "TMDB did not accept that key"));
  /* and a server that refuses everything, as one that is not there */
  while (inH)
    msg_free(msg_take());
  for (int i = 0; i < 9; i++)
    answer(i, "", i & 1 ? 503 : 429);
  memset(&st, 0, sizeof st);
  CHECK(!fetch(gen_now(), many, 9, got_seed, NULL, 0) && st.requests == 6);
  while (inH)
    msg_free(msg_take());
  /* but one that answers, and fails at many titles in a row, goes on being asked */
  answer(0, "{}", 200);
  for (int i = 1; i < 9; i++)
    answer(i, "", 500);
  memset(&st, 0, sizeof st);
  CHECK(fetch(gen_now(), many, 9, got_seed, NULL, 0) && st.requests == 9 && st.tfail == 8);
  cancel_run(); /* (its requests, which nobody sent here) */
  while (inH)
    msg_free(msg_take());
  busy();
  failing_title();
  if (fails) {
    fprintf(stderr, "%d FAILED\n", fails);
    return 1;
  }
  printf("badanswer foryou: ok\n");
  return 0;
}

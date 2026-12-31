/* A series' translated episodes (core/tmdb.c) with TMDB stood in for: a season it turned away is not taken for one
   without texts, and a show with more than 40 seasons has them all. */
#include "core/tmdb.c"

static int fails;
#define CHECK(c)                                           \
  do {                                                     \
    if (!(c)) {                                            \
      fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); \
      fails++;                                             \
    }                                                      \
  } while (0)
static pthread_mutex_t fm = PTHREAD_MUTEX_INITIALIZER;
static int calls, bad;
static const char *dir;
static double nowSec = 1000;
static unsigned frame = 1;
enum { SEASONS = 50 };
unsigned char *net_fetch_sync_hdr(const char *u, const char *h, size_t *n, int *st, int ms) {
  static const size_t CAP = 8192;
  char *b = malloc(CAP);
  const char *p = strstr(u, "/season/");
  pthread_mutex_lock(&fm);
  calls++;
  pthread_mutex_unlock(&fm);
  *st = 200;
  if (strstr(u, "/find/"))
    snprintf(b, CAP, "{\"movie_results\":[],\"tv_results\":[{\"id\":7}]}");
  else if (p) {
    int s = atoi(p + 8);
    if (s == 2 && bad) {
      free(b);
      *st = bad;
      return NULL;
    }
    snprintf(b, CAP, "{\"episodes\":[{\"episode_number\":1,\"name\":\"Titulo %d\",\"overview\":\"Texto\"}]}", s);
  } else {
    size_t o = (size_t)snprintf(b, CAP, "{\"id\":7,\"name\":\"Serie\",\"overview\":\"x\",\"genres\":[],\"seasons\":[");
    for (int i = 0; i <= SEASONS; i++)
      o += (size_t)snprintf(b + o, CAP - o, "%s{\"season_number\":%d,\"episode_count\":13}", i ? "," : "", i);
    snprintf(b + o, CAP - o, "]}");
  }
  *n = strlen(b);
  return (unsigned char *)b;
}
int store_write_atomic(const char *p, const void *d, size_t n) {
  FILE *f = fopen(p, "wb");
  if (!f)
    return 0;
  size_t w = fwrite(d, 1, n, f);
  return !fclose(f) && w == n;
}
const char *store_data_dir(void) {
  return dir;
}
const char *store_get(const char *k, const char *def) {
  return def;
}
void store_set(const char *k, const char *v) {}
void store_remove(const char *k) {}
const char *i18n_lang(void) {
  return "es";
}
int anime_map_alid(const char *id) {
  return 0;
}
int anime_map_ready(void) {
  return 1;
}
int app_anime_on(void) {
  return 0;
}
unsigned app_frame(void) {
  return frame;
}
double app_now(void) {
  return nowSec;
}
void httpd_set_key_handler(int (*fn)(const char *)) {}
unsigned net_get_hdr(const char *url, const char *hdr, NetCb cb, void *ud) {
  return 0;
}
void plat_thread_background(int n) {}
void trailerloc_videos_path(const char *kind, int id, const char *lang, const char *region, char *out, size_t cap) {}

static int has(const TmdbLoc *l, int season) {
  const char *n = "", *o = "";
  return tmdb_episode(l, season, 1, &n, &o) && *n;
}
static void look(Job *j) {
  memset(j, 0, sizeof *j);
  snprintf(j->type, sizeof j->type, "series");
  snprintf(j->id, sizeof j->id, "tt0239195");
  snprintf(j->lang, sizeof j->lang, "es");
  calls = 0;
  run(j);
}
/* what the page sees, a frame at a time, until the answer is in */
static const TmdbLoc *page(int *state) {
  for (int i = 0; i < 5000; i++) {
    frame++;
    *state = tmdb_state("series", "tt0239196", 0);
    if (*state != TMDB_PENDING)
      break;
    struct timespec t = { 0, 1000000 };
    nanosleep(&t, NULL);
  }
  return tmdb_loc("series", "tt0239196", 0);
}
int main(int argc, char **argv) {
  dir = argv[1];
  char p[1400];
  snprintf(p, sizeof p, "%s/cache", dir);
  mkdir(p, 0755);
  setenv("SB_TMDB", "http://tmdb.test/3", 1);
  tmdb_init();
  snprintf(key, sizeof key, "0123456789abcdef01234567");
  Job j;

  bad = 429; /* season 2 is turned away: the others are shown, and nothing is kept as complete */
  look(&j);
  CHECK(!j.err && j.v && j.part);
  CHECK(j.v && has(&j.v->pub, 1) && !has(&j.v->pub, 2) && has(&j.v->pub, SEASONS));
  loc_free(j.v);
  bad = 0;
  look(&j);
  CHECK(calls == SEASONS + 3 && !j.part && j.v && has(&j.v->pub, 2));
  int all = 1;
  for (int s = 0; j.v && s <= SEASONS; s++)
    all = all && has(&j.v->pub, s);
  CHECK(all);
  loc_free(j.v);
  look(&j); /* complete: from the disk now */
  CHECK(calls == 0 && j.v && has(&j.v->pub, 2));
  loc_free(j.v);

  bad = 404; /* TMDB lists a season and has no page for it: an answer, kept */
  snprintf(p, sizeof p, "%s/cache/loc/es_tt0239195.json", dir);
  remove(p);
  look(&j);
  CHECK(!j.part);
  loc_free(j.v);
  look(&j);
  CHECK(calls == 0);
  loc_free(j.v);

  /* the page: what came is shown, five minutes later the rest is asked for, and it stays up meanwhile */
  int st;
  bad = 503;
  const TmdbLoc *l = page(&st);
  CHECK(st == TMDB_READY && l && has(l, 1) && !has(l, 2) && tmdb_part("tt0239196"));
  const TmdbLoc *was = l;
  calls = 0;
  l = page(&st);
  CHECK(st == TMDB_READY && calls == 0);
  bad = 0;
  nowSec += ERR_SEC + 1;
  frame++;
  CHECK(tmdb_state("series", "tt0239196", 0) == TMDB_READY);
  for (int i = 0; i < 5000 && !(l && has(l, 2)); i++) {
    struct timespec t = { 0, 1000000 };
    nanosleep(&t, NULL);
    l = page(&st);
  }
  CHECK(l && has(l, 1) && has(l, 2) && l != was && !tmdb_part("tt0239196")); /* (the page tells them apart) */
  if (fails) {
    fprintf(stderr, "%d FAILED\n", fails);
    return 1;
  }
  printf("badanswer seasons: ok\n");
  return 0;
}

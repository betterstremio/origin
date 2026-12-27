/* The rating sources: which show and in what order, what MDBList's answer becomes, when it is asked, and the key. */
#include "core/scores.c"
#include <assert.h>
#include <math.h>
#include <unistd.h>

static char order[200], off[200], dir[] = "/tmp/scoresXXXXXX", kept[400], keptKey[96], url[400];
static int keptOld, nget, status = 200;
static NetCb netCb;
static void *netUd;
const char *store_get(const char *k, const char *d) {
  const char *v = strcmp(k, "scoreOrder") ? off : order;
  return *v ? v : d;
}
void store_set(const char *k, const char *v) {
  snprintf(strcmp(k, "scoreOrder") ? off : order, 200, "%s", v);
}
const char *store_data_dir(void) {
  return dir;
}
int store_write_atomic(const char *p, const void *d, size_t n) {
  FILE *f = fopen(p, "wb");
  if (!f)
    return 0;
  size_t w = fwrite(d, 1, n, f);
  return !fclose(f) && w == n;
}
unsigned char *cache_read(const char *k, long age, size_t *n) {
  return strcmp(k, keptKey) || (age && keptOld) ? NULL : (unsigned char *)strdup(kept);
}
void cache_write(const char *k, const unsigned char *d, size_t n) {
  snprintf(keptKey, sizeof keptKey, "%s", k);
  snprintf(kept, sizeof kept, "%.*s", (int)n, (const char *)d);
  keptOld = 0;
}
unsigned net_get(const char *u, NetCb cb, void *ud) {
  snprintf(url, sizeof url, "%s", u);
  nget++;
  netCb = cb;
  netUd = ud;
  return 1;
}
cJSON *net_json(const unsigned char *b) {
  return cJSON_Parse((const char *)b);
}
void net_json_free(cJSON *j) {
  cJSON_Delete(j);
}
unsigned char *net_fetch_sync_hdr(const char *u, const char *h, size_t *n, int *st, int ms) {
  snprintf(url, sizeof url, "%s", u);
  *st = status;
  return NULL;
}
static int (*page_)(const char *);
void httpd_set_mdblist_handler(int (*fn)(const char *)) {
  page_ = fn;
}
static Scores got;
static int calls, had;
static void on(const Scores *s, void *ud) {
  calls++;
  had = s != NULL;
  if (s)
    got = *s;
}
static void answer(int st, const char *b) {
  netCb(st, (const unsigned char *)b, strlen(b), netUd);
}

int main(void) {
  int o[SC_N];
  assert(mkdtemp(dir));
  /* the usual order; a changed one, with what it does not name (a source added later) after it */
  scores_order(o);
  for (int i = 0; i < SC_N; i++)
    assert(o[i] == i && scores_on(i));
  strcpy(order, "letterboxd,imdb,nonsense,imdb,,rt");
  scores_order(o);
  assert(o[0] == SC_LETTERBOXD && o[1] == SC_IMDB && o[2] == SC_RT && o[3] == SC_TRAKT && o[SC_N - 1] == SC_MAL);
  unsigned g = scores_gen();
  int t = o[0];
  o[0] = o[SC_N - 1];
  o[SC_N - 1] = t;
  scores_order_set(o);
  int back[SC_N];
  scores_order(back);
  assert(!memcmp(o, back, sizeof o) && scores_gen() != g);
  scores_order_set(NULL);
  scores_order(o);
  assert(!order[0] && o[0] == SC_TRAKT);
  scores_on_set(SC_TMDB, 0);
  scores_on_set(SC_MAL, 0);
  assert(!strcmp(off, "tmdb,mal") && !scores_on(SC_TMDB) && scores_on(SC_IMDB));
  scores_on_set(SC_TMDB, 1);
  assert(!strcmp(off, "mal") && scores_on(SC_TMDB));
  /* each against the most it gives */
  assert(fabsf(score_share("IMDb", "8.0") - 0.8f) < 0.001f && fabsf(score_share("Letterboxd", "4.0") - 0.8f) < 0.001f);
  assert(fabsf(score_share("Trakt", "85%") - 0.85f) < 0.001f && fabsf(score_share("Metacritic", "9") - 0.09f) < 0.001f);

  /* no key: nothing is asked. One that MDBList refuses is not kept, one it takes is */
  assert(!mdblist_has_key() && !mdblist_ask("movie", "tt0111161", on, NULL) && !nget && !calls);
  g = mdblist_generation();
  assert(page_(" short ") == 0 && page_("has/a/slash/in/it") == 0 && !url[0]);
  status = 403;
  assert(page_("abcdefghijklmnop") == 0 && strstr(url, "/user?apikey=abcdefghijklmnop"));
  status = 0;
  assert(page_("abcdefghijklmnop") == -1 && !mdblist_has_key());
  status = 200;
  assert(page_(" abcdefgh ijklmnop\n") == 1 && mdblist_has_key() && mdblist_generation() != g);
  /* a title: every scale as its source writes it; one it does not know, or with no score, left out */
  assert(mdblist_ask("movie", "tt0111161", on, NULL) && nget == 1);
  assert(!strcmp(url, "https://api.mdblist.com/imdb/movie/tt0111161/?apikey=abcdefghijklmnop"));
  answer(
      200,
      "{\"ratings\":[{\"source\":\"imdb\",\"value\":9.3,\"score\":93,\"votes\":3000000},"
      "{\"source\":\"metacritic\",\"value\":82,\"score\":82,\"votes\":22},"
      "{\"source\":\"metacriticuser\",\"value\":null,\"score\":90,\"votes\":1},"
      "{\"source\":\"tomatoes\",\"value\":89,\"score\":89},{\"source\":\"popcorn\",\"value\":98,\"score\":98},"
      "{\"source\":\"tmdb\",\"value\":87,\"score\":87,\"votes\":5},{\"source\":\"letterboxd\",\"value\":4.6,\"score\":92},"
      "{\"source\":\"rogerebert\",\"value\":3.5,\"score\":88},{\"source\":\"myanimelist\",\"value\":null,\"score\":null},"
      "{\"source\":\"new one\",\"value\":5,\"score\":50}]}");
  assert(calls == 1 && had && !strcmp(got.val[SC_IMDB], "9.3") && got.votes[SC_IMDB] == 3000000);
  assert(!strcmp(got.val[SC_MC], "82") && !strcmp(got.val[SC_MC_USERS], "9.0") && !strcmp(got.val[SC_RT], "89%"));
  assert(!strcmp(got.val[SC_POPCORN], "98%") && !strcmp(got.val[SC_TMDB], "8.7") && !strcmp(got.val[SC_EBERT], "3.5"));
  assert(!strcmp(got.val[SC_LETTERBOXD], "4.6") && !got.val[SC_MAL][0] && !got.val[SC_TRAKT][0]);
  /* kept: not asked again, and the same */
  Scores first = got;
  memset(&got, 0, sizeof got);
  assert(mdblist_ask("movie", "tt0111161", on, NULL) && nget == 1 && calls == 2 && !memcmp(&first, &got, sizeof got));
  /* days later it is asked; when it fails the kept ones serve, and after "too many" nothing is asked for a while */
  keptOld = 1;
  assert(mdblist_ask("movie", "tt0111161", on, NULL) && nget == 2 && calls == 2);
  answer(429, "{\"error\":\"limit\"}");
  assert(calls == 3 && had && !strcmp(got.val[SC_IMDB], "9.3"));
  assert(mdblist_ask("movie", "tt0111161", on, NULL) && nget == 2 && calls == 4 && had);
  assert(!mdblist_ask("series", "tt0903747", on, NULL) && nget == 2 && calls == 4);
  keyGen++; /* another key: asked at once, and the old one's late "too many" does not stop it */
  assert(mdblist_ask("series", "tt0903747", on, NULL) && nget == 3);
  NetCb lateCb = netCb;
  void *lateUd = netUd;
  keyGen++;
  lateCb(429, (const unsigned char *)"{}", 2, lateUd);
  assert(calls == 5 && mdblist_ask("series", "tt0903747", on, NULL) && nget == 4);
  answer(404, "{}");
  assert(calls == 6);
  calls = 4;
  /* a series, TMDB's numbers, and what MDBList has no page for */
  assert(mdblist_ask("series", "tmdb:1396", on, NULL) && strstr(url, "/tmdb/show/1396/?"));
  answer(404, "{}");
  assert(calls == 5 && !had);
  assert(!mdblist_ask("tv", "tt1", on, NULL) && !mdblist_ask("movie", "kitsu:1", on, NULL) &&
         !mdblist_ask("movie", "tt12/../x", on, NULL) && !mdblist_ask("movie", "tt", on, NULL) &&
         !mdblist_ask("movie", "tmdb:", on, NULL));
  /* a page: asked once however often it draws; another title's late answer is not taken for this one's */
  int n = nget;
  keptKey[0] = 0;
  assert(!mdblist_get("movie", "tt1") && !mdblist_get("movie", "tt1") && nget == n + 1);
  NetCb cb1 = netCb;
  void *ud1 = netUd;
  assert(!mdblist_get("movie", "tt2") && nget == n + 2);
  const char *one = "{\"ratings\":[{\"source\":\"imdb\",\"value\":1.1,\"score\":11}]}";
  cb1(200, (const unsigned char *)one, strlen(one), ud1);
  assert(!mdblist_get("movie", "tt2"));
  answer(200, "{\"ratings\":[{\"source\":\"imdb\",\"value\":2.2,\"score\":22}]}");
  assert(mdblist_get("movie", "tt2") && !strcmp(mdblist_get("movie", "tt2")->val[SC_IMDB], "2.2"));
  /* no answer: asked again for the same title a minute later, not before */
  n = nget;
  assert(!mdblist_get("movie", "tt3") && nget == n + 1);
  answer(500, "");
  assert(!mdblist_get("movie", "tt3") && nget == n + 1);
  page.again = 1;
  assert(!mdblist_get("movie", "tt3") && nget == n + 2);
  answer(200, "{\"ratings\":[{\"source\":\"imdb\",\"value\":3.3,\"score\":33}]}");
  assert(mdblist_get("movie", "tt3") && !strcmp(mdblist_get("movie", "tt3")->val[SC_IMDB], "3.3") && nget == n + 2);
  /* a title it does not know, and a key it refuses: not asked again while the page is open */
  static const int no[] = { 404, 401, 200 };
  for (int i = 0; i < 3; i++) {
    char id[8];
    snprintf(id, sizeof id, "tt5%d", i);
    n = nget;
    assert(!mdblist_get("movie", id) && nget == n + 1);
    answer(no[i], "{}");
    assert(!page.again && !mdblist_get("movie", id) && nget == n + 1);
  }
  n = nget;
  assert(!mdblist_get("movie", "tt60") && nget == n + 1);
  answer(200, "<html>Sign in to the network</html>");
  assert(page.again && !mdblist_get("movie", "tt60") && nget == n + 1);
  page.again = 1;
  assert(!mdblist_get("movie", "tt60") && nget == n + 2);
  answer(404, "{}");
  /* the key goes, and its file */
  mdblist_key_clear();
  char p[100];
  snprintf(p, sizeof p, "%s/mdblist.key", dir);
  assert(!mdblist_has_key() && access(p, F_OK) && !mdblist_get("movie", "tt2"));
  rmdir(dir);
  puts("scores: ok");
  return 0;
}

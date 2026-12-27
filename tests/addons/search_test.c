/* Settings > Search: which of IMDb and the addons are asked, the language asked of IMDb, and the results put together.
 */
#include "screens/search.c"
#include "core/addons.h"
#include "core/iptv_lists.h"
#include <assert.h>

static cJSON *addons;
static struct {
  char k[64], v[16];
} kv[16];
static int nkv;
static const char *appLang = "en";
cJSON *store_node(const char *key) {
  return !strcmp(key, "addons") ? addons : NULL;
}
void store_set(const char *key, const char *value) {
  int i = 0;
  while (i < nkv && strcmp(kv[i].k, key))
    i++;
  if (i == nkv)
    nkv++;
  snprintf(kv[i].k, sizeof kv[i].k, "%s", key);
  snprintf(kv[i].v, sizeof kv[i].v, "%s", value);
}
const char *store_get(const char *key, const char *fallback) {
  for (int i = 0; i < nkv; i++)
    if (!strcmp(kv[i].k, key))
      return kv[i].v;
  return fallback;
}
const char *i18n_lang(void) {
  return appLang;
}
int anime_addon_is_local(const cJSON *ad) {
  (void)ad;
  return 0;
}
cJSON *anime_addons_merge(cJSON *raw) {
  return raw;
}
/* what putting the results together calls of the rest of the app */
Scr SCR;
TopNav topNav;
double app_now(void) {
  return 100;
}
int plat_mem_total_mb(void) {
  return 0;
}
static unsigned serial = 1;
unsigned store_serial(void) {
  return serial;
}
int tmcol_is(const Item *it) {
  (void)it;
  return 0;
}
int app_disc_tab_on(int dtype) {
  (void)dtype;
  return 0;
}
const char *T(const char *en) {
  return en;
}
int iptv_count(void) {
  return 0;
}
int iptv_info(int i, IptvInfo *out) {
  (void)i;
  (void)out;
  return 0;
}
int iptv_live_defs(CatalogDef *out, int max, const char *want) {
  (void)out;
  (void)max;
  (void)want;
  return 0;
}
unsigned iptv_generation(void) {
  return 0;
}

static void asks(const char *want, int live) {
  static CatalogDef d[8];
  char got[100] = "";
  int n = sb_search_defs_chosen("x y", d, 8, live);
  for (int i = 0; i < n; i++)
    snprintf(got + strlen(got), sizeof got - strlen(got), "%.1s ", d[i].url + 8);
  if (strcmp(got, want))
    fprintf(stderr, "asked \"%s\", want \"%s\"\n", got, want);
  assert(!strcmp(got, want));
}
static void sources(void) {
  static SearchFrom f[8];
  static CatalogDef d[8];
#define SEARCHES "\"extra\":[{\"name\":\"search\"}]"
  addons = cJSON_Parse("[{\"transportUrl\":\"https://a.test/manifest.json\",\"manifest\":{\"id\":\"a\",\"name\":\"A\","
                       "\"catalogs\":[{\"id\":\"s\",\"type\":\"movie\"," SEARCHES "}]}},"
                       "{\"transportUrl\":\"https://b.test/manifest.json\",\"manifest\":{\"id\":\"b\",\"name\":\"B\","
                       "\"catalogs\":[{\"id\":\"s\",\"type\":\"movie\"," SEARCHES
                       "},{\"id\":\"t\",\"type\":\"tv\"," SEARCHES "}]}},"
                       "{\"transportUrl\":\"https://c.test/manifest.json\",\"manifest\":{\"id\":\"c\",\"name\":\"C\","
                       "\"catalogs\":[{\"id\":\"s\",\"type\":\"movie\"}]}}]");
  assert(addons);
  /* nothing chosen: all, and an addon with no search is no source */
  int n = sb_search_from(f, 8);
  assert(n == 3 && !strcmp(f[0].name, "IMDb") && !strcmp(f[1].name, "A") && !strcmp(f[2].name, "B"));
  assert(f[0].on && f[1].on && f[2].on && sb_search_imdb());
  assert(sb_search_from(f, 2) == 2);
  asks("a b b ", 0);
  asks("b ", 1);
  /* A off: not asked by Search; a collection's page and Kids' list of titles go on asking everything */
  n = sb_search_from(f, 8);
  assert(sb_search_from_set(f, n, 1, 0));
  asks("b b ", 0);
  assert(sb_search_defs_type("x", d, 8, 0) == 3);
  { /* 80 letters of two bytes: all of them are in the address, and its end */
    char q[161] = "";
    for (int i = 0; i < 80; i++)
      strcat(q, "\xd0\xb6");
    assert(sb_search_defs_type(q, d, 8, 0) == 3);
    for (int i = 0; i < 3; i++) {
      const char *s = strstr(d[i].url, "search=");
      assert(s && strlen(s) == 7 + 480 + 5 && !strcmp(s + 7 + 474, "%D0%B6.json"));
    }
  }
  /* only IMDb: no catalogue at all, but the only Live TV addon still answers a search of the channels */
  n = sb_search_from(f, 8);
  assert(!f[1].on && sb_search_from_set(f, n, 2, 0));
  asks("", 0);
  asks("b ", 1);
  /* the last one cannot be taken off */
  n = sb_search_from(f, 8);
  assert(f[0].on && !f[1].on && !f[2].on && !sb_search_from_set(f, n, 0, 0) && sb_search_imdb());
  /* only B; then B is switched off: the ones left are asked, not nobody, and B's choice is back with it */
  assert(sb_search_from_set(f, n, 2, 1));
  n = sb_search_from(f, 8);
  assert(sb_search_from_set(f, n, 0, 0) && !sb_search_imdb());
  asks("b b ", 0);
  store_set("adOn_b", "false");
  n = sb_search_from(f, 8);
  assert(n == 2 && f[0].on && f[1].on && sb_search_imdb());
  asks("a ", 0);
  store_set("adOn_b", "true");
  asks("b b ", 0);
  assert(!sb_search_imdb());
  /* a tick taken off while all counted as ticked leaves exactly the others */
  store_set("adOn_b", "false");
  n = sb_search_from(f, 8);
  assert(sb_search_from_set(f, n, 0, 0));
  asks("a ", 0);
  assert(!sb_search_imdb());
}
static void language(void) {
  char h[96];
  assert(!sb_suggest_headers(h, sizeof h));
  appLang = "pt-BR";
  assert(!strcmp(sb_suggest_headers(h, sizeof h), "x-imdb-user-country: BR\nx-imdb-user-language: pt-BR"));
  appLang = "pt";
  assert(!strcmp(sb_suggest_headers(h, sizeof h), "x-imdb-user-country: PT\nx-imdb-user-language: pt-PT"));
  store_set("sugLang", "es");
  assert(strstr(sb_suggest_headers(h, sizeof h), "es-ES"));
  store_set("sugLang", "en"); /* English in an app in Portuguese */
  assert(!sb_suggest_headers(h, sizeof h));
}
static void put(ItemList *l, const char *id, const char *name) {
  if (!l->items)
    l->items = calloc(8, sizeof(Item));
  Item *it = &l->items[l->n++];
  snprintf(it->id, sizeof it->id, "%s", id);
  snprintf(it->type, sizeof it->type, "movie");
  snprintf(it->name, sizeof it->name, "%s", name);
}
static void shown(const char *want) {
  char got[300] = "";
  for (int i = 0; i < S.items.n; i++)
    snprintf(got + strlen(got), sizeof got - strlen(got), "%s|", S.items.items[i].name);
  if (strcmp(got, want))
    fprintf(stderr, "shown \"%s\", want \"%s\"\n", got, want);
  assert(!strcmp(got, want));
}
static void results(void) {
  snprintf(S.q, sizeof S.q, "lion");
  snprintf(S.askedQ, sizeof S.askedQ, "lion");
  put(&S.top, "tt1", "O Rei Leão");
  S.ncat = 2;
  S.catCine[0] = 1;
  put(&S.cat[0], "tt1", "The Lion King");
  put(&S.cat[0], "tt3", "Lionheart");
  put(&S.cat[0], "tt2", "Lion");
  put(&S.cat[1], "tt4", "Leão de Aço");
  put(&S.cat[1], "tt3", "Leão Branco");
  merge();
  /* IMDb's title stays; Cinemeta's gives way to the other addon's, in its place */
  shown("O Rei Leão|Leão de Aço|Leão Branco|Lion|");
  /* more is typed: a title found by another name of its own stays until the answers come, one whose name stopped
     fitting goes */
  snprintf(S.q, sizeof S.q, "lion k");
  keep_fitting();
  shown("O Rei Leão|Leão de Aço|Leão Branco|");
  /* another word altogether: nothing of the last search stays */
  snprintf(S.q, sizeof S.q, "matrix");
  keep_fitting();
  shown("");
}
/* an addon's notice is left out; a title that only has such a word in its name is not */
static void notices(void) {
  for (int c = 0; c < S.ncat; c++)
    itemlist_clear(&S.cat[c]);
  itemlist_clear(&S.top);
  snprintf(S.q, sizeof S.q, "terror");
  snprintf(S.askedQ, sizeof S.askedQ, "terror");
  S.ncat = 2;
  put(&S.cat[0], "trakt:the-terror", "The Terror");
  put(&S.cat[0], "simkl:404", "Trial and Error");
  put(&S.cat[0], "yt_id:terrorvision", "Terrorvision");
  put(&S.cat[1], "addon.notice", "Add your key first");
  merge();
  shown("The Terror|Trial and Error|Terrorvision|");
  itemlist_clear(&S.cat[0]);
  put(&S.cat[0], "x:1", "Search failed: try again");
  merge();
  shown("");
  itemlist_clear(&S.cat[0]);
  put(&S.cat[0], "yt_id:1", "How to fix error 404");
  S.cat[0].items[0].video = 1;
  merge();
  shown("How to fix error 404|");
}
/* the answers kept in memory are of the addons asked then, and those of a failing one are not kept long */
static void memory(void) {
  liveOnly = 0;
  store_set("adOn_b", "true");
  serial++;
  askedOf = scope_sig();
  unsigned both = askedOf;
  S.catFail[0] = S.catFail[1] = 0;
  smem_put("terror", &S.items);
  assert(smem_get("terror"));
  serial++; /* any setting written */
  assert(scope_sig() == both && smem_get("terror"));
  store_set("nvProfile", "2"); /* somebody else's profile, with the same addons */
  serial++;
  assert(!smem_get("terror"));
  store_set("nvProfile", "0");
  serial++;
  assert(smem_get("terror"));
  store_set("adOn_a", "false");
  store_set("adOn_b", "false");
  serial++;
  assert(scope_sig() != both && !smem_get("terror"));
  store_set("adOn_a", "true");
  store_set("adOn_b", "true");
  serial++;
  assert(smem_get("terror") && smem_get("terror")->at == app_now());
  S.catFail[1] = 1;
  smem_put("terror", &S.items);
  assert(smem_get("terror")->at == app_now() - 540);
}
/* every source failed: said, also where IMDb is not asked (Live TV, Videos) */
static void failures(void) {
  for (int c = 0; c < S.ncat; c++)
    itemlist_clear(&S.cat[c]);
  itemlist_clear(&S.top);
  S.ncat = 2;
  S.topDone = S.catGone = S.catDone[0] = S.catDone[1] = 1;
  S.catFail[0] = S.catFail[1] = 1;
  S.topFail = 0;
  liveOnly = 0;
  SearchFrom f[8];
  int k = sb_search_from(f, 8);
  if (!sb_search_imdb())
    assert(sb_search_from_set(f, k, 0, 1));
  assert(sb_search_imdb());
  merge();
  assert(!S.allFailed); /* IMDb answered: it found nothing */
  liveOnly = SEARCH_LIVE;
  merge();
  assert(S.allFailed);
  S.catFail[1] = 0;
  merge();
  assert(!S.allFailed);
  S.ncat = 0;
  merge();
  assert(!S.allFailed);
  S.topDone = S.catGone = S.catDone[0] = S.catDone[1] = S.catFail[0] = 0;
  liveOnly = 0;
}
/* "Гарри Поттер и узник Азкабана" goes to the addons whole */
static void long_words(void) {
  static CatalogDef d[1];
  const char *q = "Гарри Поттер и узник Азкабана, часть 3+";
  copy_query(q);
  assert(!strcmp(S.q, q));
  store_set("adOn_a", "true");
  assert(sb_search_defs_type(S.q, d, 1, 0) == 1);
  size_t n = strlen(d[0].url);
  assert(n > 12 && !strcmp(d[0].url + n - 12, "%203%2B.json"));
}
int main(void) {
  sources();
  language();
  results();
  notices();
  memory();
  failures();
  long_words();
  puts("search sources, suggestion language and results passed");
  return 0;
}

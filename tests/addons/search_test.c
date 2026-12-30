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
unsigned store_serial(void) {
  return 1;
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
static int playlists;
static unsigned channelsRev;
int iptv_count(void) {
  return playlists;
}
cJSON *iptv_meta(const char *id) {
  (void)id;
  return NULL;
}
int iptv_is_id(const char *id) {
  return !strncmp(id, "iptv:", 5);
}
int iptv_is_search(const char *url) {
  return !strncmp(url, "iptv:?", 6);
}
void iptv_search_url(const char *q, char *out, size_t cap) {
  snprintf(out, cap, "iptv:?%s", q);
}
unsigned iptv_channels_rev(void) {
  return channelsRev;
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
/* the playlists' channels: a source of their own, asked last */
static void channels(void) {
  static SearchFrom f[8];
  static CatalogDef d[8];
  nkv = 0;
  playlists = 1;
  int n = sb_search_from(f, 8);
  assert(n == 4 && !strcmp(f[3].name, "Live TV playlists") && f[3].on);
  assert(sb_live_search_available());
  asks("a b b ", 0); /* (no Live TV tab: among films and series there are none) */
  n = sb_search_defs_chosen("x y", d, 8, SEARCH_LIVE);
  assert(n == 2 && !strcmp(d[1].url, "iptv:?x y") && !strcmp(d[1].type, "tv"));
  store_set("liveTab", "true");
  n = sb_search_defs_chosen("x y", d, 8, SEARCH_ALL);
  assert(n == 4 && iptv_is_search(d[3].url));
  assert(sb_search_defs_chosen("x y", d, 2, SEARCH_ALL) == 2 && iptv_is_search(d[1].url)); /* (its place is kept) */
  assert(sb_search_defs_type("x y", d, 8, SEARCH_ALL) == 3); /* a page of titles, Kids: not there */
  /* switched off: Live TV's own search still finds them; and they alone are no choice of sources */
  n = sb_search_from(f, 8);
  assert(sb_search_from_set(f, n, 3, 0) && sb_search_defs_chosen("x y", d, 8, SEARCH_ALL) == 3);
  assert(sb_search_defs_chosen("x y", d, 8, SEARCH_LIVE) == 2);
  n = sb_search_from(f, 8);
  assert(!f[3].on && sb_search_from_set(f, n, 3, 1));
  for (int i = 0; i < 2; i++) {
    n = sb_search_from(f, 8);
    assert(sb_search_from_set(f, n, i, 0));
  }
  n = sb_search_from(f, 8);
  assert(f[2].on && f[3].on && !sb_search_from_set(f, n, 2, 0));
  nkv = 0;
  playlists = 0;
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
/* a search kept is of no use once the playlists' channels changed (or a PIN locked them) */
static void kept(void) {
  snprintf(S.q, sizeof S.q, "news");
  Item it = { .id = "iptv:aaaaaaaa:1", .name = "News" };
  ItemList l = { .items = &it, .n = 1 };
  channelSearchSerial = scope_rev();
  smem_put("news", &l);
  assert(smem_get("news"));
  channelsRev++;
  assert(!smem_get("news"));
  smem_put("news", &l); /* (its answers were asked before that) */
  assert(!smem_get("news"));
  Item two = { .id = "iptv:aaaaaaaa:2", .name = "News" };
  assert(!same_title(&it, &two)); /* two channels of one name are two */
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
int main(void) {
  sources();
  channels();
  language();
  kept();
  results();
  puts("search sources, suggestion language and results passed");
  return 0;
}

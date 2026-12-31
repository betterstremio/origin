/* Drive the production Live TV row builder with one installed addon. */
#include "core/stremio.h"
#include "core/iptv_lists.h"
#include "core/addons.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static cJSON *addons;
static int disabled, nuvio;
static CatalogDef rows[64];
static char prio[4096]; /* Settings > Autoplay > Addon priority, as stored */
static const char *hideKey, *topKey; /* Settings > Home rows: the catalogues set Hidden and First */
static cJSON *homeRows, *catalogueRows, *nvHome; /* this profile's rows on Home and in the Catalogue, and the Nuvio
                                                    account's */
cJSON *store_node(const char *key) {
  return !strcmp(key, "addons")          ? addons
         : !strcmp(key, "homeRows")      ? homeRows
         : !strcmp(key, "catalogueRows") ? catalogueRows
         : !strcmp(key, "nvHomeCats")    ? nvHome
                                         : NULL;
}
int store_set_node(const char *key, cJSON *node) {
  cJSON **at = !strcmp(key, "catalogueRows") ? &catalogueRows : &homeRows;
  assert(at == &catalogueRows || !strcmp(key, "homeRows"));
  cJSON_Delete(*at);
  *at = node;
  return 1;
}
void store_set(const char *key, const char *value) {
  assert(!strcmp(key, "autoAddonOrder"));
  snprintf(prio, sizeof prio, "%s", value);
}
void store_remove(const char *key) {
  assert(!strcmp(key, "autoAddonOrder"));
  prio[0] = 0;
}
const char *store_get(const char *key, const char *fallback) {
  if (!strcmp(key, "autoAddonOrder"))
    return prio;
  if (!strcmp(key, "acctKind"))
    return nuvio ? "nuvio" : fallback;
  if (!strcmp(key, "liveAddon"))
    return "live";
  if (!strcmp(key, "adOn_live") && disabled)
    return "false";
  if (hideKey && !strcmp(key, hideKey))
    return "hide";
  if (topKey && !strcmp(key, topKey))
    return "top";
  return fallback;
}
int anime_addon_is_local(const cJSON *ad) {
  (void)ad;
  return 0;
}
cJSON *anime_addons_merge(cJSON *raw) {
  return raw;
}
const char *T(const char *en) {
  return en;
}
const char *T1(const char *en, const char *k, const char *v) {
  static char s[200];
  const char *p = strchr(en, '{');
  assert(p && !strncmp(p + 1, k, strlen(k)));
  snprintf(s, sizeof s, "%.*s%s%s", (int)(p - en), en, v, strchr(p, '}') + 1);
  return s;
}
static int offline;
int net_link_down(void) {
  return offline;
}
int iptv_is_id(const char *id) {
  return !strncmp(id, "iptv:", 5);
}
int iptv_allowed(const char *id) {
  (void)id;
  return 0;
}
struct cJSON *iptv_meta(const char *id) {
  (void)id;
  return NULL;
}
unsigned iptv_meta_rev(void) {
  return 0;
}
double app_now(void) {
  return 0;
}
void audiolang_alias(const char *id, const char *imdb) {
  (void)id;
  (void)imdb;
}
/* No playlists in this test: the rows come from the addon alone. */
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

/* Settings > Home rows. home_is: the files Home asks, in order */
static void home_is(const char *want) {
  static CatalogDef hd[16];
  char got[300] = "";
  int n = sb_home_defs_all(hd, 16);
  for (int i = 0; i < n; i++) {
    const char *f = strrchr(hd[i].url, '/') + 1;
    snprintf(got + strlen(got), sizeof got - strlen(got), "%s%.*s", i ? " " : "", (int)strcspn(f, "."), f);
  }
  if (strcmp(got, want)) {
    fprintf(stderr, "Home shows \"%s\", want \"%s\"\n", got, want);
    assert(0);
  }
}
static void home_reset(void) {
  cJSON_Delete(homeRows);
  homeRows = NULL;
}
static void catalogue_is(const char *want) {
  static CatalogDef d[8];
  char got[200] = "";
  int n = sb_all_defs(d, 8);
  for (int i = 0; i < n; i++) {
    const char *f = strrchr(d[i].url, '/') + 1;
    snprintf(got + strlen(got), sizeof got - strlen(got), "%s%.*s", i ? " " : "", (int)strcspn(f, "."), f);
  }
  if (strcmp(got, want)) {
    fprintf(stderr, "the Catalogue shows \"%s\", want \"%s\"\n", got, want);
    assert(0);
  }
}
static void home_rows(void) {
  static HomeRow hr[8], ho[8];
  static CatalogDef hd[8];
  assert(sb_home_rows(ROWS_HOME, hr, 2) == 2);
  int n = sb_home_rows(ROWS_HOME, hr, 8);
  assert(n == 4 && sb_home_from() == HOME_FROM_ONLY_HERE);
  for (int i = 0; i < n; i++)
    for (int j = 0; j < i; j++)
      assert(strcmp(hr[i].id, hr[j].id));
  home_is("countries films sport news");
  /* the older choices, one key a catalogue, still count */
  char hide[24], top[24];
  snprintf(hide, sizeof hide, "hrow_%s", hr[1].id);
  snprintf(top, sizeof top, "hrow_%s", hr[3].id);
  hideKey = hide;
  topKey = top;
  home_is("news countries sport");
  assert(sb_all_defs(hd, 8) == 4 && strstr(hd[1].url, "/films.json")); /* (the Catalogue keeps it) */
  assert(sb_home_rows(ROWS_HOME, hr, 8) == 4 && hr[1].hidden && !hr[3].hidden);
  /* the first change keeps them, and they are not read any more */
  sb_home_hide(ROWS_HOME, &hr[0], 1, 1);
  home_is("news sport");
  hideKey = topKey = NULL;
  home_is("news sport");
  /* one shown again goes last of an order; the order is the viewer's */
  sb_home_hide(ROWS_HOME, &hr[1], 1, 0);
  home_is("news sport films");
  assert(sb_home_order(ROWS_HOME, ho, 8) == 3);
  HomeRow t = ho[0];
  ho[0] = ho[2];
  ho[2] = t;
  sb_home_order_set(ROWS_HOME, ho, 3);
  home_is("films sport news");
  sb_home_order_set(ROWS_HOME, NULL, 0);
  home_is("films sport news"); /* (the addon's order) */
  sb_home_hide(ROWS_HOME, hr, 4, 1);
  home_is(""); /* all hidden: not Cinemeta's rows in their place */
  sb_home_hide(ROWS_HOME, hr, 4, 0);
  home_is("countries films sport news");
  home_reset();
  /* with no order chosen, hiding one does not fix the places of the rest */
  sb_home_hide(ROWS_HOME, &hr[1], 1, 1);
  assert(!cJSON_GetObjectItem(homeRows, "order"));
  home_reset();
}
/* the Catalogue tab's rows, chosen on their own: Home's choices do not touch them, nor theirs Home's */
static void catalogue_rows(void) {
  static HomeRow r[8], o[8];
  catalogue_is("countries films sport news");
  assert(sb_home_rows(ROWS_CATALOGUE, r, 8) == 4);
  sb_home_hide(ROWS_CATALOGUE, &r[1], 1, 1);
  catalogue_is("countries sport news");
  home_is("countries films sport news");
  assert(!homeRows);
  sb_home_hide(ROWS_HOME, &r[0], 1, 1);
  home_is("films sport news");
  catalogue_is("countries sport news");
  assert(sb_home_order(ROWS_CATALOGUE, o, 8) == 3);
  HomeRow t = o[0];
  o[0] = o[2];
  o[2] = t;
  sb_home_order_set(ROWS_CATALOGUE, o, 3);
  catalogue_is("news sport countries");
  home_is("films sport news");
  sb_home_order_set(ROWS_CATALOGUE, NULL, 0);
  sb_home_hide(ROWS_CATALOGUE, r, 4, 1);
  catalogue_is("");
  sb_home_hide(ROWS_CATALOGUE, r, 4, 0);
  catalogue_is("countries films sport news");
  /* the older keys and a Nuvio account's rows are Home's only */
  home_reset();
  cJSON_Delete(catalogueRows);
  catalogueRows = NULL;
  char hide[24];
  snprintf(hide, sizeof hide, "hrow_%s", r[1].id);
  hideKey = hide;
  home_is("countries sport news");
  catalogue_is("countries films sport news");
  hideKey = NULL;
  nuvio = 1;
  nvHome = cJSON_Parse("[]");
  assert(sb_home_rows(ROWS_CATALOGUE, r, 8) == 4);
  sb_home_hide(ROWS_CATALOGUE, &r[0], 1, 1);
  catalogue_is("films sport news");
  nuvio = 0;
  cJSON_Delete(nvHome);
  nvHome = NULL;
  cJSON_Delete(catalogueRows);
  catalogueRows = NULL;
}
/* the catalogues of every addon, or of one; and a Nuvio account's settings, which rule until this device's are chosen
 */
static void home_addons(void) {
  static HomeRow hr[8];
  cJSON *was = addons;
  addons = cJSON_Parse("[{\"transportUrl\":\"https://a.test/manifest.json\",\"manifest\":{\"id\":\"a\",\"name\":\"A\","
                       "\"catalogs\":[{\"id\":\"a1\",\"type\":\"movie\"},{\"id\":\"a2\",\"type\":\"movie\"}]}},"
                       "{\"transportUrl\":\"https://w.test/manifest.json\",\"manifest\":{\"id\":"
                       "\"io.github.better-stremio.whattowatchnext\",\"name\":\"W\","
                       "\"catalogs\":[{\"id\":\"w1\",\"type\":\"movie\"}]}},"
                       "{\"transportUrl\":\"https://b.test/manifest.json\",\"manifest\":{\"id\":\"b\",\"name\":\"B\","
                       "\"catalogs\":[{\"id\":\"b1\",\"type\":\"movie\"}]}}]");
  assert(addons && sb_home_rows(ROWS_HOME, hr, 8) == 4 &&
         !strcmp(hr[2].addonId, "io.github.better-stremio.whattowatchnext"));
  static CatalogDef pin[4];
  home_is("a1 a2 b1");
  assert(sb_pinned_defs(pin, 4) == 1);
  sb_home_hide(ROWS_HOME, &hr[2], 1, 1);
  assert(sb_pinned_defs(pin, 4) == 0);
  sb_home_hide(ROWS_HOME, &hr[2], 1, 0);
  sb_home_addon_set(ROWS_HOME, "b");
  home_is("b1");
  assert(sb_pinned_defs(pin, 4) == 0 && !strcmp(sb_home_addon(ROWS_HOME), "b"));
  /* ordered while some are left out: those keep their places */
  static HomeRow ho[8];
  sb_home_addon_set(ROWS_HOME, "");
  assert(sb_home_order(ROWS_HOME, ho, 8) == 3);
  HomeRow t = ho[0];
  ho[0] = ho[2];
  ho[2] = t;
  sb_home_order_set(ROWS_HOME, ho, 3);
  home_is("b1 a2 a1");
  sb_home_addon_set(ROWS_HOME, "a");
  assert(sb_home_order(ROWS_HOME, ho, 8) == 2);
  t = ho[0];
  ho[0] = ho[1];
  ho[1] = t;
  sb_home_order_set(ROWS_HOME, ho, 2);
  home_is("a1 a2");
  sb_home_addon_set(ROWS_HOME, "");
  home_is("b1 a1 a2");
  sb_home_order_set(ROWS_HOME, NULL, 0);
  sb_home_addon_set(ROWS_HOME, "gone"); /* an addon that is not there: every one's, never an empty Home */
  home_is("a1 a2 b1");
  assert(!*sb_home_addon(ROWS_HOME) && sb_pinned_defs(pin, 4) == 1);
  sb_home_addon_set(ROWS_HOME, "");
  home_reset();
  nuvio = 1;
  nvHome = cJSON_Parse(
      "[{\"addon_id\":\"b\",\"type\":\"movie\",\"catalog_id\":\"b1\",\"order\":0,\"custom_title\":\"Mine\"},"
      "{\"addon_id\":\"a\",\"type\":\"movie\",\"catalog_id\":\"a2\",\"order\":1},"
      "{\"addon_id\":\"a\",\"type\":\"movie\",\"catalog_id\":\"a1\",\"order\":2,\"enabled\":false}]");
  home_is("b1 a2");
  assert(sb_home_from() == HOME_FROM_ACCOUNT && sb_home_rows(ROWS_HOME, hr, 8) == 0);
  sb_home_from_set(HOME_FROM_HERE); /* starts as the account's, its titles kept */
  home_is("b1 a2");
  assert(sb_home_from() == HOME_FROM_HERE && sb_home_rows(ROWS_HOME, hr, 8) == 4 && hr[0].hidden &&
         !strcmp(hr[3].title, "Mine"));
  sb_home_hide(ROWS_HOME, &hr[0], 1, 0);
  home_is("b1 a2 a1");
  sb_home_from_set(HOME_FROM_ACCOUNT);
  home_is("b1 a2");
  sb_home_from_set(HOME_FROM_HERE); /* (this device's choices were kept) */
  home_is("b1 a2 a1");
  nuvio = 0;
  cJSON_Delete(nvHome);
  nvHome = NULL;
  home_reset();
  cJSON_Delete(addons);
  addons = was;
}

/* Settings > Autoplay > Addon priority: A is installed twice (a1, a2), B names its streams in the object form, one addon
   has no id (its address holds a key), one gives no streams */
static cJSON *stream_addon(const char *url, const char *id, const char *name, const char *res) {
  char b[400];
  snprintf(b, sizeof b, "{\"transportUrl\":\"https://%s/manifest.json\",\"manifest\":{\"id\":\"%s\",\"name\":\"%s\","
                        "\"types\":[\"anime\"],\"resources\":[%s]}}", url, id, name, res);
  return cJSON_Parse(b);
}
static void prio_is(const char *names, const char *hosts) {
  static StreamAddon l[ADDONS_MAX];
  unsigned long long k[ADDONS_MAX];
  char got[200] = "", inst[200] = "";
  int n = sb_addon_prio(l, ADDONS_MAX), nk = sb_addon_prio_keys(k, ADDONS_MAX);
  for (int i = 0; i < n; i++)
    snprintf(got + strlen(got), sizeof got - strlen(got), "%s", l[i].name);
  for (int i = 0; i < nk; i++) {
    const cJSON *ad;
    cJSON_ArrayForEach(ad, addons)
      if (sb_addon_instance_key(ad) == k[i])
        snprintf(inst + strlen(inst), sizeof inst - strlen(inst), "%.2s ",
                 cJSON_GetObjectItem(ad, "transportUrl")->valuestring + 8);
  }
  if (strcmp(got, names) || strcmp(inst, hosts))
    printf("addons %s (want %s), installations %s(want %s)\n", got, names, inst, hosts);
  assert(!strcmp(got, names) && !strcmp(inst, hosts));
}
static void addon_priority(void) {
  static StreamAddon l[ADDONS_MAX], w[4];
  cJSON *kept = addons;
  addons = cJSON_CreateArray();
  cJSON_AddItemToArray(addons, stream_addon("a1.test", "a", "A", "\"stream\""));
  cJSON_AddItemToArray(addons, stream_addon("m1.test", "m", "M", "\"meta\""));
  cJSON_AddItemToArray(addons, stream_addon("b1.test", "live", "B", "{\"name\":\"stream\",\"types\":[\"tv\"]}"));
  cJSON_AddItemToArray(addons, stream_addon("a2.test", "a", "A2", "\"catalog\",\"stream\""));
  cJSON_AddItemToArray(addons, stream_addon("c1.test/key=secret", "", "C", "\"stream\""));
  prio_is("ABC", "a1 b1 a2 c1 "); /* nothing saved: the account's order, each addon once */
  assert(sb_addon_prio(l, ADDONS_MAX) == 3);
  w[0] = l[1], w[1] = l[0];
  sb_addon_prio_set(w, 2);
  prio_is("BAC", "b1 a1 a2 c1 "); /* both of A move, C (not named) follows */
  w[0] = l[2], w[1] = l[1], w[2] = l[0];
  sb_addon_prio_set(w, 3);
  prio_is("CBA", "c1 b1 a1 a2 ");
  assert(!strstr(prio, "secret") && strlen(prio) <= 3 * 17); /* no address is stored */
  disabled = 1; /* B switched off here: gone from both, back in its place after */
  prio_is("CA", "c1 a1 a2 ");
  disabled = 0;
  prio_is("CBA", "c1 b1 a1 a2 ");
  cJSON_AddItemToArray(addons, stream_addon("d1.test", "d", "D", "\"stream\"")); /* a new one joins at the end */
  prio_is("CBAD", "c1 b1 a1 a2 d1 ");
  char again[4096];
  snprintf(again, sizeof again, "%.*s,1234,%s,zz", (int)strcspn(prio, ","), prio, prio);
  store_set("autoAddonOrder", again); /* one named twice, one not installed, rubbish at the end */
  prio_is("CBAD", "c1 b1 a1 a2 d1 ");
  unsigned long long all[ADDONS_MAX], two[2];
  assert(sb_addon_prio(l, 2) == 2 && sb_addon_prio_keys(all, ADDONS_MAX) == 5 && sb_addon_prio_keys(two, 2) == 2);
  assert(two[0] == all[0] && two[1] == all[1]);
  sb_addon_prio_set(NULL, 0);
  prio_is("ABCD", "a1 b1 a2 c1 d1 ");
  cJSON_Delete(addons);
  addons = kept;
}

/* a title without streams: the account has no addon for them, or only none for this title */
static void need_addon(void) {
  cJSON *was = addons;
  addons = cJSON_Parse("[{\"transportUrl\":\"https://m.test/manifest.json\",\"manifest\":{\"id\":\"meta\",\"types\":"
                       "[\"movie\"],\"resources\":[\"catalog\",\"meta\"]}}]");
  assert(!strcmp(sb_streams_need_addon("movie", "tt1"), "You have no addon with streams. Install one in Stremio."));
  nuvio = 1;
  assert(!strcmp(sb_streams_need_addon("movie", "tt1"), "You have no addon with streams. Install one in Nuvio."));
  nuvio = 0;
  offline = 1; /* (a new one could not have come in) */
  assert(!strcmp(sb_streams_need_addon("movie", "tt1"), "No internet connection") && sb_no_stream_addon());
  offline = 0;
  assert(!sb_streams_need_addon("tv", "iptv:1")); /* a playlist's channel needs none */
  cJSON_AddItemToArray(addons, cJSON_Parse("{\"transportUrl\":\"https://s.test/manifest.json\",\"manifest\":{\"id\":"
                                           "\"live\",\"types\":[\"series\"],\"resources\":[{\"name\":\"stream\"}]}}"));
  assert(!sb_streams_need_addon("series", "tt1"));
  assert(!sb_streams_need_addon("movie", "tt1")); /* (none for a film, but one is installed) */
  disabled = 1; /* switched off here: installing one is not what is missing */
  assert(!sb_no_stream_addon() && !sb_streams_need_addon("series", "tt1"));
  disabled = 0;
  cJSON_Delete(addons);
  addons = NULL; /* no list yet */
  assert(sb_no_stream_addon());
  addons = was;
}
int main(void) {
  need_addon();
  addon_priority();
  addons = cJSON_Parse("[{\"transportUrl\":\"https://example.test/manifest.json\",\"manifest\":{\"id\":\"live\","
                       "\"catalogs\":[{\"id\":\"countries\",\"type\":\"tv\",\"extra\":[{\"name\":\"genre\",\"options\":[]}]},"
                       "{\"id\":\"films\",\"type\":\"movie\"},{\"id\":\"sport\",\"type\":\"tv\"},"
                       "{\"id\":\"news\",\"type\":\"tv\"}]}}]");
  assert(addons);
  cJSON *manifest = cJSON_GetObjectItem(addons->child, "manifest");
  cJSON *first = cJSON_GetObjectItem(manifest, "catalogs")->child;
  cJSON *genre = cJSON_GetObjectItem(first, "extra")->child;
  cJSON *options = cJSON_GetObjectItem(genre, "options");
  for (int i = 0; i < 100; ++i) {
    char name[16];
    snprintf(name, sizeof name, "Country%d", i);
    cJSON_AddItemToArray(options, cJSON_CreateString(name));
  }
  home_rows();
  catalogue_rows();
  home_addons();
  assert(sb_live_defs(NULL, 0) == 1);
  assert(sb_live_defs(rows, 0) == 0);
  assert(sb_live_defs(rows, 3) == 3);
  assert(!rows[0].extra[0] && strstr(rows[1].url, "/sport.json") && strstr(rows[2].url, "/news.json"));
  assert(sb_live_defs(rows, 64) == 63); /* All, 60 categories, Sport and News */
  assert(strstr(rows[60].url, "genre=Country59") && strstr(rows[62].url, "/news.json"));
  cJSON_AddBoolToObject(genre, "isRequired", 1);
  assert(sb_live_defs(rows, 3) == 3);
  assert(strstr(rows[0].url, "genre=Country0") && strstr(rows[2].url, "/news.json"));
  /* Two long catalogues share the remaining rows after reserving News. */
  cJSON_AddItemToObject(first->next->next, "extra", cJSON_Duplicate(cJSON_GetObjectItem(first, "extra"), 1));
  assert(sb_live_defs(rows, 64) == 64);
  assert(strstr(rows[30].url, "/countries/genre=Country30"));
  assert(strstr(rows[31].url, "/sport/genre=Country0"));
  assert(strstr(rows[62].url, "/sport/genre=Country31") && strstr(rows[63].url, "/news.json"));
  /* The board has 64 rows but its catalogue buffer holds only 60 definitions. */
  static CatalogDef defs[60];
  assert(sb_live_defs(defs, 60) == 60);
  assert(strstr(defs[59].url, "/news.json"));
  cJSON_AddItemToArray(addons, cJSON_Parse("{\"transportUrl\":\"https://other.test/manifest.json\",\"manifest\":{"
                                          "\"id\":\"other\",\"catalogs\":[{\"id\":\"local\",\"type\":\"tv\"}]}}"));
  assert(sb_live_defs(defs, 60) == 60);
  disabled = 1;
  assert(sb_live_defs(defs, 60) == 1 && strstr(defs[0].url, "/local.json"));
  disabled = 0;
  assert(sb_live_defs(defs, 60) == 60 && strstr(defs[59].url, "/news.json"));
  /* Settings > Hero source: every catalogue is listed once, its id finds it again, and a gone one finds none. */
  static CatPick picks[SB_PICK_MAX];
  int np = sb_catalog_picks(picks, SB_PICK_MAX);
  assert(np == 5 && sb_catalog_picks(picks, 2) == 2);
  np = sb_catalog_picks(picks, SB_PICK_MAX);
  for (int i = 0; i < np; i++) {
    CatalogDef d;
    char id[16];
    assert(picks[i].title[0] && picks[i].addon[0]);
    assert(sb_catalog_pick_def(picks[i].id, &d));
    sb_catalog_id(&d, id, sizeof id);
    assert(!strcmp(id, picks[i].id));
    for (int j = 0; j < i; j++)
      assert(strcmp(picks[j].id, picks[i].id));
  }
  CatalogDef gone;
  assert(!sb_catalog_pick_def("", &gone) && !sb_catalog_pick_def("c00000000", &gone));
  disabled = 1;
  assert(sb_catalog_picks(picks, SB_PICK_MAX) == 1); /* (the addon switched off: only the other one is left) */
  disabled = 0;
  /* Stremio's "channel" type is Live TV's too (#486): a live channel addon that has no "tv" catalogue */
  cJSON_AddItemToArray(
      addons, cJSON_Parse("{\"transportUrl\":\"https://chan.test/manifest.json\",\"manifest\":{\"id\":\"chan\","
                          "\"types\":[\"channel\"],\"catalogs\":[{\"id\":\"canais\",\"type\":\"channel\",\"extra\":["
                          "{\"name\":\"genre\",\"options\":[\"Esportes\"]},{\"name\":\"search\"}]},"
                          "{\"id\":\"films\",\"type\":\"movie\",\"extra\":[{\"name\":\"search\"}]}]}}"));
  const cJSON *live[4];
  assert(sb_live_addons(live, 4) == 3 && live[2] == cJSON_GetArrayItem(addons, 2));
  CatalogDef found[8];
  assert(sb_search_defs_type("x", found, 8, 1) == 1 && !strcmp(found[0].type, "channel") &&
         strstr(found[0].url, "/catalog/channel/canais/search=x"));
  assert(sb_search_defs_type("x", found, 8, 0) == 2);
  assert(sb_type_channel("tv") && sb_type_channel("channel") && !sb_type_channel("movie") && !sb_type_channel(NULL));
  /* what plays live: a "tv" channel, a "channel" played as itself; not a video of a YouTube-like channel */
  assert(sb_live_play("tv", "a", "a:1") && sb_live_play("channel", "grtv:ch:x", "grtv:ch:x"));
  assert(sb_live_play("radio", "r:1", "r:1") && !sb_live_play("events", "e:1", "e:1"));
  assert(sb_live_play("channel", "grtv:ch:x", "") && sb_live_play("channel", "grtv:ch:x", NULL));
  assert(!sb_live_play("channel", "yt_id:UC1", "yt_id:UC1:v1") && !sb_live_play("movie", "tt1", "tt1"));
  cJSON_Delete(addons);
  puts("Live TV catalogue budget, channel types and addon priority passed");
  return 0;
}

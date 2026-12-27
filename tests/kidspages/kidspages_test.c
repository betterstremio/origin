/* "See all" in a Kids profile: the gate is content with some of a page, and the rest of it must still come. */
#include "core/iptv.h"
#include "core/iptv_lists.h"
#include "core/kidsgate.h"
#include "core/net.h"
#include "core/stremio.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- an addon with 300 titles in pages of 100; `whole`: it goes to the page `skip` is in, as some do */
static int whole, asks, last, hasMore;
unsigned net_get(const char *url, NetCb cb, void *ud) {
  const char *p = strstr(url, "skip=");
  int skip = p ? atoi(p + 5) : 0, tv = strstr(url, "/tv/") != NULL;
  asks++;
  if (whole)
    skip = skip / 100 * 100;
  cJSON *o = cJSON_CreateObject(), *m = cJSON_AddArrayToObject(o, "metas");
  for (int i = skip; i < skip + 100 && i < last; i++) {
    cJSON *e = cJSON_CreateObject();
    char id[32];
    snprintf(id, sizeof id, tv ? "ch%d" : "tt%d", 1000 + i);
    cJSON_AddStringToObject(e, "id", id);
    cJSON_AddStringToObject(e, "type", tv ? "tv" : "movie");
    cJSON_AddItemToArray(m, e);
  }
  if (hasMore)
    cJSON_AddBoolToObject(o, "hasMore", skip + 100 < last);
  char *b = cJSON_PrintUnformatted(o);
  cb(200, (unsigned char *)b, strlen(b), ud);
  free(b);
  cJSON_Delete(o);
  return 1;
}
cJSON *net_json(const unsigned char *b) {
  return cJSON_Parse((const char *)b);
}
void net_json_free(cJSON *j) {
  cJSON_Delete(j);
}
int iptv_is_def(const char *path) {
  (void)path;
  return 0;
}
void iptv_catalog(const char *url, int skip, int n, int first, void (*cb)(ItemList *, int, void *), void *ud) {
  (void)url, (void)skip, (void)n, (void)first, (void)cb, (void)ud;
}
int anime_map_alid(const char *imdb) {
  (void)imdb;
  return 0;
}
int app_anime_on(void) {
  return 0;
}

/* ---- the gate: one title in `every` is for a child */
static int kids, every;
int kg_on(void) {
  return kids;
}
int kg_state(const char *type, const char *id) {
  return !strcmp(type, "tv") || atoi(id + 2) % every == 0;
}
void kg_list(ItemList *l, int enough, KgCb cb, void *ud) {
  int n = 0, i = 0;
  for (; i < l->n && !(enough && n >= enough); i++)
    if (kg_state(l->items[i].type, l->items[i].id))
      l->items[n++] = l->items[i];
  if (i < l->n)
    l->total = i;
  l->n = n;
  cb(l, ud);
}
void kg_list_first(ItemList *l, int enough, KgCb cb, void *ud) {
  kg_list(l, enough, cb, ud);
}

/* ---- the grid, as catgrid.c does it */
static struct {
  char id[600][16];
  int n, skip, more, dry, most, dups;
} G;
static void page(ItemList *l, int more, void *ud) {
  (void)ud;
  int add = 0;
  for (int i = 0; i < l->n; i++) {
    int dup = 0;
    for (int k = 0; k < G.n && !dup; k++)
      dup = !strcmp(G.id[k], l->items[i].id);
    G.dups += dup;
    if (!dup && G.n < 600)
      snprintf(G.id[G.n++], sizeof G.id[0], "%s", l->items[i].id), add++;
  }
  G.most = l->n > G.most ? l->n : G.most;
  G.skip += l->total;
  G.dry = add ? 0 : G.dry + 1;
  if (!l->total || G.dry > 3 || (hasMore && !more))
    G.more = 0;
  itemlist_free(l);
}
static int see_all(const char *type) {
  CatalogDef d = { 0 };
  snprintf(d.type, sizeof d.type, "%s", type);
  snprintf(d.path, sizeof d.path, "http://a/catalog/%s/top", type);
  snprintf(d.url, sizeof d.url, "http://a/catalog/%s/top.json", type);
  memset(&G, 0, sizeof G);
  G.more = 1;
  asks = 0;
  for (int i = 0; G.more && i < 100; i++)
    sb_catalog_page(&d, G.skip, page, NULL);
  return G.n;
}
static int bad;
static void ok(const char *what, int yes) {
  if (!yes) {
    printf("FAILED: %s (%d titles, %d at most at once, %d requests, %d twice)\n", what, G.n, G.most, asks, G.dups);
    bad++;
  }
}
int main(void) {
  last = 300;
  every = 1;
  see_all("movie");
  ok("the usual profile", G.n == 300 && G.most == 100 && asks == 4 && !G.dups);
  kids = 1;
  for (whole = 0; whole < 2; whole++)
    for (hasMore = 0; hasMore < 2; hasMore++) {
      every = 1;
      see_all("movie");
      ok("all of them allowed", G.n == 300 && G.most <= 24 && asks <= 4 && !G.dups);
      every = 3;
      see_all("movie");
      ok("a third allowed", G.n == 100 && G.most <= 24 && asks <= 4 && !G.dups);
      every = 1;
      see_all("tv");
      ok("channels", G.n == 300 && asks <= 4 && !G.dups);
    }
  whole = hasMore = 0;
  last = 30; /* one short page */
  see_all("movie");
  ok("one page", G.n == 30 && asks == 2);
  kids = 0;
  see_all("movie");
  ok("the usual profile after it", G.n == 30 && G.most == 30);
  if (!bad)
    puts("kidspages: ok");
  return bad != 0;
}

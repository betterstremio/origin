/* A catalogue row with a copy on disk: the copy shows at once, and the addon is asked only when an answer could
   replace it (the copy is 12 h old or more, and older than the addon's own cacheMaxAge). */
#include "core/addons.h"
#include "core/net.h"
#include "core/iptv.h"
#include "core/iptv_lists.h"
#include "core/plaintext.h"
#include "core/stremio.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static long copyAge = -1, hintAge; /* -1: no copy on disk; the addon's cacheMaxAge, 0: none */
static int asked, shown, written;
static char slim[2000], firstId[64];
static NetCb pendCb;
static void *pendUd;
cJSON *store_branch(const char *key, int create) {
  (void)key;
  (void)create;
  return NULL;
}
cJSON *store_node(const char *key) {
  (void)key;
  return NULL;
}
const char *store_get(const char *key, const char *fallback) {
  (void)key;
  return fallback;
}
int anime_addon_is_local(const cJSON *ad) {
  (void)ad;
  return 0;
}
cJSON *anime_addons_merge(cJSON *raw) {
  return raw;
}
/* Live TV playlists (core/iptv_lists.c, not linked): no playlist rows here */
int iptv_is_def(const char *url) {
  (void)url;
  return 0;
}
void iptv_catalog(const char *url, int skip, int n, int first, void (*cb)(ItemList *list, int more, void *ud),
                  void *ud) {
  (void)url, (void)skip, (void)n, (void)first, (void)cb, (void)ud;
}
const char *T(const char *en) {
  return en;
}
unsigned SDL_GetTicks(void) {
  return 0;
}
int anime_map_alid(const char *imdb) {
  (void)imdb;
  return 0;
}
int app_anime_on(void) {
  return 0;
}
unsigned char *cache_read(const char *key, long maxAge, size_t *len) {
  (void)maxAge;
  char b[256];
  if (!strncmp(key, "cah:", 4))
    snprintf(b, sizeof b, "%ld", hintAge);
  else if (copyAge >= 0)
    snprintf(b, sizeof b, "[{\"id\":\"tt0000001\",\"type\":\"movie\",\"name\":\"Kept\"}]");
  else
    return NULL;
  *len = strlen(b);
  return (unsigned char *)strdup(b);
}
int cache_file(const char *key, long maxAge, char *path, size_t cap) {
  (void)key;
  (void)path;
  (void)cap;
  return copyAge >= 0 && !(maxAge > 0 && copyAge > maxAge);
}
void cache_write(const char *key, const unsigned char *data, size_t n) {
  if (!strncmp(key, "cat:", 4) || !strncmp(key, "catv:", 5)) {
    written++;
    snprintf(slim, sizeof slim, "%.*s", (int)n, (const char *)data);
  }
}
cJSON *net_json(const unsigned char *body) {
  return cJSON_Parse((const char *)body);
}
void net_json_free(cJSON *j) {
  cJSON_Delete(j);
}
unsigned net_get(const char *url, NetCb cb, void *ud) {
  (void)url;
  asked++;
  pendCb = cb;
  pendUd = ud;
  return 1;
}
/* a catalogue as odd addons write it: numbers for texts, an object for the list, a web page's markup */
static char odd[400];
static void on_odd(ItemList *l, int cached, void *ud) {
  (void)cached;
  (void)ud;
  snprintf(odd, sizeof odd, "%d", l ? l->total < 0 ? -1 : l->n : -2);
  for (int i = 0; l && i < l->n; i++)
    snprintf(odd + strlen(odd), sizeof odd - strlen(odd), "|%s=%s,%s", l->items[i].id, l->items[i].name,
             l->items[i].description);
  itemlist_free(l);
}
static const char *odd_list(const char *b) {
  sb_catalog_url("https://addon.test/catalog/movie/odd.json", "movie", 16, on_odd, NULL);
  pendCb(200, (const unsigned char *)b, strlen(b), pendUd);
  return odd;
}
static const char *plain(const char *s) {
  static char b[200];
  snprintf(b, sizeof b, "%s", s);
  plain_text(b);
  return b;
}
static void odd_answers(void) {
  assert(!strcmp(odd_list("{\"metas\":[{\"id\":12345,\"name\":2012},{\"id\":\"x\",\"name\":\"1917\"},{\"id\":1.5}]}"),
                 "2|12345=2012,|x=1917,"));
  assert(!strcmp(odd_list("{\"metas\":{\"1\":{\"id\":\"a\",\"name\":\"A\"},\"7\":{\"id\":\"b\",\"name\":\"B\"}}}"),
                 "2|a=A,|b=B,"));
  assert(!strcmp(odd_list("{\"metas\":{\"error\":\"no\"}}"), "-1")); /* an object that is no list */
  assert(!strcmp(
      odd_list("{\"metas\":[null,5,\"x\",[],{\"id\":\"a\",\"name\":\"Tom &amp; Jerry&#39;s\",\"description\":\"<p>A "
               "<b>bold</b> story.<br/>Second &#8230;</p>\"}]}"),
      "1|a=Tom & Jerry's,A bold story. Second \xe2\x80\xa6"));
  /* markup goes, and what only looks like it stays */
  assert(!strcmp(plain("I <3 you, a < b, a<b and c>d, <Unknown> & co; AT&T; <>"),
                 "I <3 you, a < b, a<b and c>d, <Unknown> & co; AT&T; <>"));
  assert(!strcmp(plain("I &lt;3 you &amp;lt; &lt;b&gt;"), "I <3 you &lt; <b>")); /* read once */
  assert(
      !strcmp(plain("<a href=\"http://x.test/?a=1\">Link</a>, <BR />one<br>two <i>three</i>"), "Link, one two three"));
  assert(!strcmp(plain("&eacute;t&#xE9;&nbsp;&#0;&#99999999999;&#xd800;&bogus;&"),
                 "\xc3\xa9t\xc3\xa9 &#0;&#99999999999;&#xd800;&bogus;&"));
  assert(!strcmp(plain("cut <a href=\"x"), "cut <a href=\"x") && !strcmp(plain("<p></p>"), "") &&
         !strcmp(plain(""), ""));
}
static void on_row(ItemList *l, int cached, void *ud) {
  (void)cached;
  (void)ud;
  if (l) {
    shown++;
    snprintf(firstId, sizeof firstId, "%s", l->n ? l->items[0].id : "");
  }
  itemlist_free(l);
}
static void row(void) {
  asked = shown = written = 0;
  pendCb = NULL;
  sb_catalog_url("https://addon.test/catalog/movie/top.json", "movie", 16, on_row, NULL);
  if (pendCb) {
    const char *b = "{\"metas\":[{\"id\":\"tt0000002\",\"type\":\"movie\",\"name\":\"New\"}]}";
    pendCb(200, (const unsigned char *)b, strlen(b), pendUd);
  }
}

int main(void) {
  odd_answers();
  copyAge = -1; /* no copy: asked, shown and kept */
  row();
  assert(asked == 1 && shown == 1 && written == 1);
  copyAge = 3600; /* an hour old: the copy is the answer, nothing asked */
  row();
  assert(asked == 0 && shown == 1 && written == 0);
  copyAge = 86400; /* a day old, the addon holds its lists 2 days: the copy is the answer */
  hintAge = 2 * 86400;
  row();
  assert(asked == 0 && shown == 1);
  hintAge = 0; /* a day old: the copy shows, the answer replaces it */
  row();
  assert(asked == 1 && shown == 2 && written == 1);
  { /* a channel with a whole address for its id: a stand-in on the card, the id itself in the copy on disk, and that
       copy gives the same card */
    static const char id[] = "cnc:VGFtaWxVbHRyYVByb3ZpZGVyOjpodHRwczovL3R2LmV4YW1wbGUubmV0L2NoYW5uZWxzL29uZQ==";
    char b[400], was[64];
    copyAge = -1;
    sb_catalog_url("https://addon.test/catalog/tv/all.json", "tv", 16, on_row, NULL);
    snprintf(b, sizeof b, "{\"metas\":[{\"id\":\"%s\",\"type\":\"tv\",\"name\":\"One\"}]}", id);
    pendCb(200, (const unsigned char *)b, strlen(b), pendUd);
    assert(firstId[0] && strcmp(firstId, id) && !strncmp(firstId, "cnc:", 4));
    assert(strstr(slim, id) && !strstr(slim, firstId));
    char *full = addon_id_full(firstId);
    assert(full && !strcmp(full, id));
    free(full);
    snprintf(was, sizeof was, "%s", firstId);
    Item it;
    cJSON *l = cJSON_Parse(slim);
    sb_fill_item(&it, cJSON_GetArrayItem(l, 0), "tv");
    cJSON_Delete(l);
    assert(!strcmp(it.id, was));
  }
  { /* the table is full and the row's first channel is the oldest in it: the one after it pushes its id out. The row
       shows; its copy on disk would have the stand-in, and is not written */
    char one[100], two[100], b[500], s[64];
    snprintf(one, sizeof one, "cnc:one%080d", 1);
    snprintf(two, sizeof two, "cnc:two%080d", 2);
    for (int i = 0; i < 9000; i++) {
      snprintf(b, sizeof b, "cnc:%080d", i);
      addon_id_short(i == 808 ? one : b, s, sizeof s); /* (9000 - 8192: the oldest left) */
    }
    written = shown = 0;
    sb_catalog_url("https://addon.test/catalog/tv/full.json", "tv", 16, on_row, NULL);
    snprintf(b, sizeof b, "{\"metas\":[{\"id\":\"%s\",\"type\":\"tv\"},{\"id\":\"%s\",\"type\":\"tv\"}]}", one, two);
    pendCb(200, (const unsigned char *)b, strlen(b), pendUd);
    assert(shown == 1 && addon_id_lost(firstId) && !written);
    /* asked again, both are known: kept */
    sb_catalog_url("https://addon.test/catalog/tv/full.json", "tv", 16, on_row, NULL);
    pendCb(200, (const unsigned char *)b, strlen(b), pendUd);
    assert(written == 1 && strstr(slim, one) && strstr(slim, two));
  }
  puts("catalogue copy passed");
  return 0;
}

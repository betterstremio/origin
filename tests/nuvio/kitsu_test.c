/* The list of addons with the Anime tab's own added to it (src/core/anime_addon.c), when the profile changes to one
   with as many addons: the real store sets the profiles aside, and a new list often sits at the address the last one had */
#include "core/anime_addon.h"
#include "core/json.h"
#include "core/net.h"
#include "core/store.h"
#include "core/stremio.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define KITSU "{\"id\":\"community.anime.kitsu\",\"name\":\"Kitsu\",\"resources\":[\"meta\"],\"types\":[\"series\"]}"
#define ADDONS 6
void plat_thread_background(void) {}
cJSON *net_json(const unsigned char *b) {
  return cJSON_Parse((const char *)b);
}
void net_json_free(cJSON *j) {
  cJSON_Delete(j);
}
unsigned net_file(const char *path, NetCb cb, void *ud) {
  (void)path;
  (void)cb;
  (void)ud;
  return 0;
}
unsigned net_get(const char *url, NetCb cb, void *ud) {
  (void)url;
  cb(200, (const unsigned char *)KITSU, strlen(KITSU), ud);
  return 0;
}
cJSON *sb_addons_account(void) {
  return store_node("addons");
}
int sb_addon_on(const cJSON *ad) {
  (void)ad;
  return 1;
}
static void addons_put(const char *who) {
  cJSON *a = cJSON_CreateArray();
  for (int i = 0; i < ADDONS; i++) {
    char j[200];
    snprintf(j, sizeof j,
             "{\"transportUrl\":\"https://%s%d.test/manifest.json\",\"manifest\":{\"id\":\"%s%d\",\"catalogs\":[]}}",
             who, i, who, i);
    cJSON_AddItemToArray(a, cJSON_Parse(j));
  }
  store_set_node("addons", a);
}
int main(int argc, char **argv) {
  static const char *const KEYS[] = { "addons" };
  if (argc < 2)
    return 2;
  store_init(argv[1]);
  addons_put("sport");
  store_scope_swap("sports", "films", KEYS, 1);
  addons_put("films");
  anime_addon_set(1);
  int wrong = 0, same = 0, stale = 0;
  for (int i = 0; i < 200; i++) {
    const char *want = i % 2 ? "https://sport" : "https://films";
    const cJSON *raw = sb_addons_account();
    cJSON *l = anime_addons_merge(sb_addons_account());
    wrong += cJSON_GetArraySize(l) != ADDONS + 1 ||
             strncmp(js_str(cJSON_GetArrayItem(l, 0), "transportUrl", ""), want, strlen(want)) != 0;
    if (i % 2)
      store_scope_swap("sports", "films", KEYS, 1);
    else
      store_scope_swap("films", "sports", KEYS, 1);
    same += sb_addons_account() == raw;
  }
  for (int i = 0; i < 200; i++) { /* one addon for another, by a sync: as many as before */
    const char *want = i % 2 ? "https://sport" : "https://films";
    addons_put(i % 2 ? "sport" : "films");
    cJSON *l = anime_addons_merge(sb_addons_account());
    stale += strncmp(js_str(cJSON_GetArrayItem(l, 0), "transportUrl", ""), want, strlen(want)) != 0;
  }
  printf(stale ? "FAIL: the addons from before a sync %d times of 200\n" : "after a sync: passed\n", stale);
  printf(wrong ? "FAIL: the last profile's addons %d times of 200\n" : "all passed\n", wrong);
  printf("(the new list at the last one's address: %d times)\n", same);
  return wrong || stale;
}

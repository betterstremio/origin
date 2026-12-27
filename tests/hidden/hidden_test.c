/* The titles put away as "Not interested" (core/hidden.c): what counts as the same title, what is left out of a list,
   bringing them back, and what older builds kept. */
#include "core/hidden.h"
#include "store_stub.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static Item title(const char *type, const char *id, const char *name) {
  Item it;
  memset(&it, 0, sizeof it);
  snprintf(it.type, sizeof it.type, "%s", type);
  snprintf(it.id, sizeof it.id, "%s", id);
  snprintf(it.name, sizeof it.name, "%s", name);
  return it;
}
static void test_add_and_back(void) {
  store_is("{}");
  Item a = title("movie", "tt1", "One"), b = title("series", "kitsu:7", "Seven"), none = title("movie", "", "No id");
  assert(!hidden_has("movie", "tt1") && !hidden_count() && !store_node("recsDismissedTT"));
  hidden_add(&a);
  hidden_add(&a); /* (once) */
  hidden_add(&b);
  hidden_add(&none);
  assert(hidden_count() == 2 && hidden_has("movie", "tt1") && hidden_has("series", "kitsu:7"));
  assert(!hidden_has("movie", "tt11") && !hidden_has("movie", "") && !hidden_has("movie", NULL));
  /* the name is kept with it, in the order they were put away */
  const char *type, *id, *name;
  assert(hidden_entry(cJSON_GetArrayItem(hidden_list(), 1), &type, &id, &name));
  assert(!strcmp(type, "series") && !strcmp(id, "kitsu:7") && !strcmp(name, "Seven"));
  assert(!hidden_remove("movie", "tt2") && hidden_remove("movie", "tt1"));
  assert(hidden_count() == 1 && !hidden_has("movie", "tt1") && hidden_has("series", "kitsu:7"));
  hidden_clear();
  assert(!hidden_count() && !hidden_has("series", "kitsu:7") && !store_node("recsDismissedTT"));
}
/* an IMDb id is one title however it is typed; another addon's id says nothing without its type */
static void test_same_title(void) {
  store_is("{}");
  Item a = title("movie", "tt1", ""), b = title("movie", "tmdb:550", "");
  hidden_add(&a);
  hidden_add(&b);
  assert(hidden_has(NULL, "tt1") && hidden_has("series", "tt1"));
  assert(hidden_has("movie", "tmdb:550") && !hidden_has("series", "tmdb:550"));
}
static void test_filter(void) {
  store_is("{}");
  static Item v[600];
  for (int i = 0; i < 600; i++) {
    char id[32];
    snprintf(id, sizeof id, i % 2 ? "tt%d" : "x:%d", i);
    v[i] = title("movie", id, "");
  }
  ItemList l = { v, 600, 600 };
  assert(!hidden_filter(&l) && l.n == 600);
  for (int i = 0; i < 600; i += 3)
    hidden_add(&v[i]);
  assert(hidden_count() == 200 && hidden_filter(&l) == 200 && l.n == 400);
  assert(l.total == 600); /* (what the addon sent: the next page starts after it) */
  for (int i = 0; i < l.n; i++) /* the others, in their order */
    assert(atoi(strpbrk(v[i].id, "0123456789")) == i / 2 * 3 + 1 + i % 2);
  Item at5 = v[5];
  assert(hidden_drop(&l, &at5) == 5 && l.n == 399 && hidden_drop(&l, &at5) == -1);
  Item film = title("movie", "tmdb:1", ""), show = title("series", "tmdb:1", "");
  ItemList one = { &film, 1, 1 };
  assert(hidden_drop(&one, &show) == -1 && one.n == 1); /* (another title) */
  ItemList empty = { NULL, 0, 0 };
  assert(!hidden_filter(&empty) && !hidden_filter(NULL) && hidden_drop(&empty, &at5) == -1);
}
/* builds before this one kept bare IMDb ids, and most of the same titles once more under their TMDB keys */
static void test_older_builds(void) {
  store_is("{\"recsDismissedTT\":[\"tt1\",\"tt2\"],\"recsDismissed\":[10,20,30]}");
  assert(hidden_has("movie", "tt1") && hidden_has("series", "tt2") && hidden_count() == 3);
  Item c = title("movie", "tt3", "Three");
  hidden_add(&c);
  assert(hidden_count() == 4);
  assert(hidden_remove("movie", "tt1") && !hidden_has("movie", "tt1") && hidden_has("movie", "tt2"));
  hidden_clear();
  assert(!hidden_count() && !store_node("recsDismissed"));
  store_is("{\"recsDismissed\":[10]}"); /* (only a TMDB key: it still counts, and can be brought back) */
  assert(hidden_count() == 1 && !hidden_has("movie", "tt1"));
  store_is("{\"recsDismissedTT\":{\"no\":1}}"); /* (not a list) */
  assert(!hidden_count() && !hidden_has("movie", "tt1"));
}
/* the screens look at the version: it moves with the titles, not with every write to the store */
static void test_version(void) {
  store_is("{\"recsDismissedTT\":[\"tt1\"]}");
  unsigned v = hidden_version();
  store_set_node("other", cJSON_CreateNumber(1));
  assert(hidden_version() == v);
  Item b = title("movie", "tt2", "");
  hidden_add(&b);
  assert(hidden_version() != v);
  v = hidden_version();
  store_is("{\"recsDismissedTT\":[\"tt1\",\"tt9\"]}"); /* another profile's, as many */
  assert(hidden_version() != v && !hidden_has("movie", "tt2") && hidden_has("movie", "tt9"));
}
int main(void) {
  test_add_and_back();
  test_same_title();
  test_filter();
  test_older_builds();
  test_version();
  cJSON_Delete(root);
  puts("hidden titles passed");
  return 0;
}

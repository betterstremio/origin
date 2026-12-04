/* The per-profile swap of the store: A's data set aside, B's in its place, and back again to exactly what A had. */
#include "core/store.h"
#include "core/json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
void plat_thread_background(int nice) {
  (void)nice;
}

static int fails, checks;
#define CHECK(c, what)                               \
  do {                                               \
    checks++;                                        \
    if (!(c)) {                                      \
      fails++;                                       \
      printf("FAIL %s (line %d)\n", what, __LINE__); \
    }                                                \
  } while (0)
static long live;
static __thread int failAlloc;
static void *count_alloc(size_t n) {
  if (failAlloc)
    return NULL;
  size_t *p = malloc(n + sizeof(size_t));
  if (!p)
    return NULL;
  *p = n;
  __atomic_add_fetch(&live, 1, __ATOMIC_SEQ_CST);
  return p + 1;
}
static void count_free(void *q) {
  if (!q)
    return;
  __atomic_sub_fetch(&live, 1, __ATOMIC_SEQ_CST);
  free((size_t *)q - 1);
}
static void failed_sets(void) {
  cJSON_Hooks hooks = { count_alloc, count_free };
  cJSON_InitHooks(&hooks);
  store_set_node("failedKept", cJSON_Parse("[{\"transportUrl\":\"kept\"}]"));
  long base = __atomic_load_n(&live, __ATOMIC_SEQ_CST);
  cJSON *fresh = cJSON_Parse("{\"a\":1}");
  failAlloc = 1;
  int r = store_set_node("failedFresh", fresh);
  failAlloc = 0;
  CHECK(r == 0 && !store_node("failedFresh"), "no memory for a new key: refused, nothing stored");
  CHECK(__atomic_load_n(&live, __ATOMIC_SEQ_CST) == base, "the refused node was freed by the store");
  cJSON *next = cJSON_Parse("[{\"transportUrl\":\"next\"}]");
  failAlloc = 1;
  r = store_set_node("failedKept", next);
  failAlloc = 0;
  CHECK(r == 0 && !strcmp(js_str(cJSON_GetArrayItem(store_node("failedKept"), 0), "transportUrl", ""), "kept"),
        "no memory to replace: what was kept stays");
  CHECK(__atomic_load_n(&live, __ATOMIC_SEQ_CST) == base, "the node that did not replace it was freed");
  cJSON *mine = store_node("failedKept");
  CHECK(store_set_node("failedKept", mine) == 1 && store_node("failedKept") == mine,
        "the store's own node: no allocation");
  failAlloc = 1;
  CHECK(store_set_node("failedKept", mine) == 1 && store_node("failedKept") == mine,
        "the store's own node needs no memory");
  failAlloc = 0;
  store_remove("branchO");
  store_remove("branchA");
  failAlloc = 1;
  CHECK(store_branch("branchO", 0) == NULL && store_branch("branchA", 1) == NULL, "a branch with no memory: NULL");
  failAlloc = 0;
  CHECK(__atomic_load_n(&live, __ATOMIC_SEQ_CST) == base && !store_node("branchO") && !store_node("branchA"),
        "and nothing left behind");
  cJSON *o = store_branch("branchO", 0), *a = store_branch("branchA", 1);
  CHECK(cJSON_IsObject(o) && o == store_node("branchO") && cJSON_IsArray(a) && a == store_node("branchA"),
        "a missing branch is made and is the store's");
  CHECK(store_branch("branchO", 0) == o && store_branch("branchA", 1) == a, "an existing one is returned as it is");
  cJSON_AddNumberToObject(o, "x", 1);
  CHECK(cJSON_IsArray(store_branch("branchO", 1)) && !cJSON_IsObject(store_node("branchO")),
        "one of the other kind is replaced");
  store_remove("branchO");
  store_remove("branchA");
  store_remove("failedKept");
  cJSON_InitHooks(NULL);
}
static const char *const K[] = { "lib", "addons", "nvLastSync" };
int main(int argc, char **argv) {
  if (argc < 2)
    return 2;
  store_init(argv[1]);
  failed_sets();
  store_set("uiLang", "fr");
  store_set_node("lib", cJSON_Parse("{\"tt1\":{\"_id\":\"tt1\",\"name\":\"A's film\"}}"));
  store_set_node("addons", cJSON_Parse("[{\"transportUrl\":\"a\"}]"));
  store_set("nvLastSync", "111");
  CHECK(store_set_node("addons", cJSON_Parse("[{\"transportUrl\":\"b\"}]")) &&
            !strcmp(js_str(cJSON_GetArrayItem(store_node("addons"), 0), "transportUrl", ""), "b"),
        "a node is replaced by the new one");
  store_set_node("addons", cJSON_Parse("[{\"transportUrl\":\"a\"}]"));
  char *before = cJSON_PrintUnformatted(store_node("lib"));
  store_scope_swap("nv-x-p1", "nv-x-p2", K, 3);
  CHECK(!store_node("lib") && !store_node("addons") && !store_get("nvLastSync", NULL),
        "a profile new here starts empty");
  CHECK(!strcmp(store_get("uiLang", ""), "fr"), "settings stay with the device");
  store_set_node("lib", cJSON_Parse("{\"tt2\":{\"_id\":\"tt2\",\"name\":\"B's film\"}}"));
  store_set("nvLastSync", "222");
  for (int i = 0; i < 20; i++) {
    store_scope_swap("nv-x-p2", "nv-x-p1", K, 3);
    char *now = cJSON_PrintUnformatted(store_node("lib"));
    CHECK(now && !strcmp(now, before), "A comes back byte for byte (at once after B)");
    free(now);
    CHECK(!strcmp(store_get("nvLastSync", ""), "111"), "with its last sync");
    store_scope_swap("nv-x-p1", "nv-x-p2", K, 3);
    CHECK(!strcmp(store_get("nvLastSync", ""), "222"), "B too");
    CHECK(cJSON_GetObjectItem(store_node("lib"), "tt2") != NULL, "B's title");
  }
  free(before);
  store_scope_forget("nv-");
  char p[1200];
  struct stat st;
  snprintf(p, sizeof p, "%s/acct/nv-x-p1.json", argv[1]);
  CHECK(stat(p, &st) != 0, "sign-out leaves no file behind");
  printf("%d checks, %d failed\n", checks, fails);
  return fails != 0;
}
